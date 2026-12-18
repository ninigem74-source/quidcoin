// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Quidcoin post-quantum key and signing commands (SLH-DSA-SHA2-256s).
// Keys are returned to the caller and never stored by the node: keeping them safe is the user's job.

#include <addresstype.h>
#include <coins.h>
#include <core_io.h>
#include <key_io.h>
#include <node/coin.h>
#include <node/context.h>
#include <policy/policy.h>
#include <pow.h>
#include <sync.h>
#include <validation.h>
#include <primitives/transaction.h>
#include <rpc/server.h>
#include <rpc/server_util.h>
#include <rpc/util.h>
#include <script/interpreter.h>
#include <script/pqsig.h>
#include <script/sign.h>
#include <support/cleanse.h>
#include <util/strencodings.h>
#include <util/moneystr.h>
#include <util/string.h>
#include <util/translation.h>
#include <common/messages.h>
#include <consensus/consensus.h>
#include <node/transaction.h>
#include <index/txindex.h>
#include <txdb.h>
#include <txmempool.h>

#include <crypto/sha256.h>
#include <util/fs.h>
#include <util/time.h>
#include <fstream>

#include <map>
#include <optional>
#include <vector>

namespace {
std::string AddressForProgram(const uint256& program, unsigned version = 2)
{
    return EncodeDestination(WitnessUnknown{version, std::vector<unsigned char>(program.begin(), program.end())});
}

std::vector<unsigned char> ParseFixedHex(const UniValue& v, size_t size, const std::string& name)
{
    std::vector<unsigned char> out{ParseHexV(v, name)};
    if (out.size() != size) throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be %u bytes", name, size));
    return out;
}
} // namespace

static RPCMethod pqgetnewkey()
{
    return RPCMethod{
        "pqgetnewkey",
        "Create a new post-quantum (SLH-DSA-SHA2-256s) key pair and its qd1 address.\n"
        "The node does NOT store the private key. Write it down and keep it safe: anyone with it can spend the coins, and if you lose it the coins are gone.\n"
        "type \"fast\" (from the block-3000 update): an ML-DSA-65 key instead (qd1r address, 32-byte private key seed), much smaller and faster to spend.\n",
        {{"type", RPCArg::Type::STR, RPCArg::Default{"vault"}, "vault (SLH-DSA, qd1z) or fast (ML-DSA, qd1r)"}},
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "address", "the address to receive coins"},
            {RPCResult::Type::STR_HEX, "pubkey", "public key (64 bytes)"},
            {RPCResult::Type::STR_HEX, "privkey", "PRIVATE key (128 bytes). Keep secret."},
        }},
        RPCExamples{HelpExampleCli("pqgetnewkey", "")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            std::vector<unsigned char> pk, sk;
            const std::string type{request.params[0].isNull() ? "vault" : request.params[0].get_str()};
            if (type == "fast") {
                if (!MLDSAKeyGen(pk, sk)) throw JSONRPCError(RPC_INTERNAL_ERROR, "key generation failed");
                UniValue r(UniValue::VOBJ);
                r.pushKV("address", AddressForProgram(MLDSAKeyProgram(pk), 3));
                r.pushKV("pubkey", HexStr(pk));
                r.pushKV("privkey", HexStr(sk));
                memory_cleanse(sk.data(), sk.size());
                return r;
            }
            if (type != "vault") throw JSONRPCError(RPC_INVALID_PARAMETER, "type must be vault or fast");
            if (!PQKeyGen(pk, sk)) throw JSONRPCError(RPC_INTERNAL_ERROR, "key generation failed");
            UniValue r(UniValue::VOBJ);
            r.pushKV("address", AddressForProgram(PQSingleKeyProgram(pk)));
            r.pushKV("pubkey", HexStr(pk));
            r.pushKV("privkey", HexStr(sk));
            memory_cleanse(sk.data(), sk.size());
            return r;
        },
    };
}

static RPCMethod pqcreatemultisig()
{
    return RPCMethod{
        "pqcreatemultisig",
        "Create a 2-of-3 post-quantum address from three public keys. The order of the keys matters: keep it.\n",
        {{"pubkeys", RPCArg::Type::ARR, RPCArg::Optional::NO, "the three public keys (hex), in order",
            {{"pubkey", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, ""}}}},
        RPCResult{RPCResult::Type::OBJ, "", "", {{RPCResult::Type::STR, "address", "the 2-of-3 address"}}},
        RPCExamples{HelpExampleCli("pqcreatemultisig", "\"[\\\"pk1\\\",\\\"pk2\\\",\\\"pk3\\\"]\"")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const UniValue& keys{request.params[0].get_array()};
            if (keys.size() != 3) throw JSONRPCError(RPC_INVALID_PARAMETER, "exactly 3 public keys are needed");
            const auto a{ParseFixedHex(keys[0], PQ_PUBKEY_SIZE, "pubkey 1")}, b{ParseFixedHex(keys[1], PQ_PUBKEY_SIZE, "pubkey 2")}, c{ParseFixedHex(keys[2], PQ_PUBKEY_SIZE, "pubkey 3")};
            UniValue r(UniValue::VOBJ);
            r.pushKV("address", AddressForProgram(PQMultisigProgram(a, b, c)));
            return r;
        },
    };
}

static RPCMethod pqsignrawtransaction()
{
    return RPCMethod{
        "pqsignrawtransaction",
        "Sign the inputs of a raw transaction that spend post-quantum outputs, with the given private keys.\n"
        "Inputs must be in the node's UTXO set or mempool. For 2-of-3 inputs, give the three public keys (in creation order).\n"
        "Run it again with another key to add the second 2-of-3 signature. Each signature takes a few seconds.\n",
        {
            {"hexstring", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "the transaction hex"},
            {"privkeys", RPCArg::Type::ARR, RPCArg::Optional::NO, "private keys (hex)", {{"privkey", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, ""}}},
            {"multisig_pubkeys", RPCArg::Type::ARR, RPCArg::Default{UniValue::VARR}, "list of 3-key lists for 2-of-3 inputs",
                {{"keys", RPCArg::Type::ARR, RPCArg::Optional::OMITTED, "", {{"pubkey", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, ""}}}}},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR_HEX, "hex", "the (partly) signed transaction"},
            {RPCResult::Type::BOOL, "complete", "true if every input is fully signed and valid"},
        }},
        RPCExamples{HelpExampleCli("pqsignrawtransaction", "\"hex\" \"[\\\"privkey\\\"]\"")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            CMutableTransaction mtx;
            if (!DecodeHexTx(mtx, request.params[0].get_str())) throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");

            std::vector<std::vector<unsigned char>> sks;
            std::vector<std::vector<unsigned char>> fast_seeds;
            for (const UniValue& k : request.params[1].get_array().getValues()) {
                std::vector<unsigned char> key{ParseHexV(k, "privkey")};
                if (key.size() == MLDSA_SEED_SIZE) fast_seeds.push_back(std::move(key));
                else if (key.size() == PQ_SECKEY_SIZE) sks.push_back(std::move(key));
                else throw JSONRPCError(RPC_INVALID_PARAMETER, "privkey must be 128 bytes (Vault) or 32 bytes (Fast)");
            }
            std::vector<std::vector<std::vector<unsigned char>>> msets;
            if (!request.params[2].isNull()) {
                for (const UniValue& set : request.params[2].get_array().getValues()) {
                    if (set.get_array().size() != 3) throw JSONRPCError(RPC_INVALID_PARAMETER, "each multisig key list needs 3 keys");
                    msets.push_back({ParseFixedHex(set[0], PQ_PUBKEY_SIZE, "pubkey"), ParseFixedHex(set[1], PQ_PUBKEY_SIZE, "pubkey"), ParseFixedHex(set[2], PQ_PUBKEY_SIZE, "pubkey")});
                }
            }

            std::map<COutPoint, Coin> coins;
            for (const CTxIn& in : mtx.vin) coins[in.prevout];
            node::FindCoins(EnsureAnyNodeContext(request.context), coins);

            bool complete{true};
            std::vector<bool> signed_ok(mtx.vin.size(), false);
            for (unsigned i = 0; i < mtx.vin.size(); ++i) {
                const Coin& coin{coins.at(mtx.vin[i].prevout)};
                if (coin.IsSpent()) throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("input %u not found or already spent", i));
                const CScript& spk{coin.out.scriptPubKey};
                // block-5555 update: one signature per address. An earlier, fully signed input that spends the
                // same address carries the signature; this input just points to it.
                if (g_quid_shared_sig.load() && i <= 0xffff) {
                    bool shared{false};
                    for (unsigned j = 0; j < i && !shared; ++j) {
                        if (signed_ok[j] && coins.at(mtx.vin[j].prevout).out.scriptPubKey == spk) {
                            mtx.vin[i].scriptWitness.stack = {std::vector<unsigned char>{static_cast<unsigned char>(j & 0xff), static_cast<unsigned char>(j >> 8)}};
                            shared = true;
                        }
                    }
                    if (shared) continue;
                }
                if (IsMLDSAOutputScript(spk)) {
                    // Fast (ML-DSA) input
                    const uint256 program{std::span<const unsigned char>{spk.data() + 2, 32}};
                    const uint256 sighash{SignatureHash(spk, mtx, i, SIGHASH_ALL, coin.out.nValue, SigVersion::WITNESS_V0)};
                    for (const auto& seed : fast_seeds) {
                        std::vector<unsigned char> pk;
                        if (!MLDSAPubKeyFromSeed(seed, pk) || MLDSAKeyProgram(pk) != program) continue;
                        std::vector<unsigned char> sig;
                        if (!MLDSASign(seed, sighash, sig)) throw JSONRPCError(RPC_INTERNAL_ERROR, "signing failed");
                        mtx.vin[i].scriptWitness.stack = {sig, pk};
                        break;
                    }
                    const CTransaction tx_check{mtx};
                    ScriptError serror;
                    if (!VerifyScript(mtx.vin[i].scriptSig, spk, &mtx.vin[i].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS,
                                      TransactionSignatureChecker(&tx_check, i, coin.out.nValue, MissingDataBehavior::FAIL), &serror)) {
                        complete = false;
                    } else {
                        signed_ok[i] = true;
                    }
                    continue;
                }
                if (!IsPQOutputScript(spk)) throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("input %u is not a post-quantum output", i));
                const uint256 program{std::span<const unsigned char>{spk.data() + 2, 32}};
                const CScript script_code{spk};
                const uint256 sighash{SignatureHash(script_code, mtx, i, SIGHASH_ALL, coin.out.nValue, SigVersion::WITNESS_V0)};
                auto& stack{mtx.vin[i].scriptWitness.stack};

                bool handled{false};
                // Single key
                for (const auto& sk : sks) {
                    const std::span<const unsigned char> pk{sk.data() + 64, 64};
                    if (PQSingleKeyProgram(pk) != program) continue;
                    std::vector<unsigned char> sig;
                    if (!PQSign(sk, sighash, sig)) throw JSONRPCError(RPC_INTERNAL_ERROR, "signing failed");
                    stack = {sig, std::vector<unsigned char>(pk.begin(), pk.end())};
                    handled = true;
                    break;
                }
                // 2-of-3
                if (!handled) {
                    std::optional<std::vector<std::vector<unsigned char>>> keys;
                    if (stack.size() == 6) keys = {{stack[3], stack[4], stack[5]}};
                    for (const auto& set : msets) {
                        if (PQMultisigProgram(set[0], set[1], set[2]) == program) keys = set;
                    }
                    if (keys && PQMultisigProgram((*keys)[0], (*keys)[1], (*keys)[2]) == program) {
                        if (stack.size() != 6) stack = {{}, {}, {}, (*keys)[0], (*keys)[1], (*keys)[2]};
                        for (int j = 0; j < 3; ++j) {
                            int present{0};
                            for (int m = 0; m < 3; ++m) present += !stack[m].empty();
                            if (present >= 2 || !stack[j].empty()) continue;
                            for (const auto& sk : sks) {
                                if (!std::equal(sk.begin() + 64, sk.end(), (*keys)[j].begin())) continue;
                                std::vector<unsigned char> sig;
                                if (!PQSign(sk, sighash, sig)) throw JSONRPCError(RPC_INTERNAL_ERROR, "signing failed");
                                stack[j] = sig;
                            }
                        }
                    }
                }
                // Check this input
                const CTransaction tx_check{mtx};
                ScriptError serror;
                if (!VerifyScript(mtx.vin[i].scriptSig, spk, &mtx.vin[i].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&tx_check, i, coin.out.nValue, MissingDataBehavior::FAIL), &serror)) {
                    complete = false;
                } else {
                    signed_ok[i] = true;
                }
            }
            for (auto& sk : sks) memory_cleanse(sk.data(), sk.size());
            for (auto& sk : fast_seeds) memory_cleanse(sk.data(), sk.size());
            UniValue r(UniValue::VOBJ);
            r.pushKV("hex", EncodeHexTx(CTransaction(mtx)));
            r.pushKV("complete", complete);
            return r;
        },
    };
}

static RPCMethod getcanaryinfo()
{
    return RPCMethod{
        "getcanaryinfo",
        "List the canary addresses: coins sent there can never be spent unless a signature or hash is broken "
        "(see the whitepaper, section 8b). If a block ever spends one, the node shows a loud warning.\n"
        "Check their balance with: scantxoutset start '[\"addr(<address>)\"]'\n",
        {},
        RPCResult{RPCResult::Type::ARR, "", "", {{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "name", "C1 single key, C2 2-of-3, C3 program hash"},
            {RPCResult::Type::STR, "address", "the canary address"},
            {RPCResult::Type::STR_HEX, "scriptPubKey", "the locking script"}}}}},
        RPCExamples{HelpExampleCli("getcanaryinfo", "")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            static const char* names[]{"C1 single key", "C2 2-of-3", "C3 program hash", "C4 ML-DSA Fast-address trap (spending it switches on the ML-DSA escape rule)"};
            UniValue r(UniValue::VARR);
            auto scripts{QuidcoinCanaryScripts()};
            // C4 as the consensus rule sees it (a known test key with -test=mldsacanary on regtest).
            scripts.back() = QuidMLDSATriggerScript(EnsureAnyChainman(request.context).GetConsensus());
            for (size_t i = 0; i < scripts.size(); ++i) {
                uint256 program;
                std::copy(scripts[i].begin() + 2, scripts[i].end(), program.begin());
                UniValue o(UniValue::VOBJ);
                o.pushKV("name", names[i]);
                o.pushKV("address", AddressForProgram(program, scripts[i][0] == OP_3 ? 3 : 2));
                o.pushKV("scriptPubKey", HexStr(scripts[i]));
                r.push_back(std::move(o));
            }
            return r;
        },
    };
}

static UniValue SplitToJSON(const std::optional<QuidSplitInfo>& info, const CChain& chain) EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    UniValue o(UniValue::VOBJ);
    o.pushKV("split", info.has_value());
    if (!info) return o;
    o.pushKV("other_tip", info->tip->GetBlockHash().GetHex());
    o.pushKV("other_height", info->tip->nHeight);
    o.pushKV("our_height", chain.Height());
    o.pushKV("fork_height", info->fork->nHeight);
    o.pushKV("blocks_to_undo", info->undo);
    o.pushKV("blocks_to_add", info->add);
    o.pushKV("work_ratio", info->work_ratio);
    o.pushKV("ahead_seconds", info->since > 0 ? TicksSinceEpoch<std::chrono::seconds>(NodeClock::now()) - info->since : 0);
    o.pushKV("switch_offered", info->ready);
    o.pushKV("switching", info->switching);
    std::string msg;
    if (info->switching) {
        msg = strprintf("Switching: now at height %d, other chain at %d.", chain.Height(), info->tip->nHeight);
    } else if (info->ready) {
        msg = strprintf("Another chain has %.1fx more work and has led for 6+ hours. Switching undoes %d blocks; payments in them go back to waiting.", info->work_ratio, info->undo);
    } else {
        msg = "A competing chain exists but has not had 4x more work for 6 hours. No action needed.";
    }
    o.pushKV("message", msg);
    return o;
}

static RPCMethod getchainsplit()
{
    return RPCMethod{
        "getchainsplit",
        "Show whether this node set aside a competing chain with more work (a chain split). The Switch button "
        "(switchchain) is offered only when the other chain has at least 4x our work since the split AND has kept "
        "that lead for 6 hours. Switching is never automatic.\n",
        {},
        RPCResult{RPCResult::Type::ANY, "", "object: split (bool), other_tip, other_height, our_height, fork_height, blocks_to_undo, blocks_to_add, work_ratio, ahead_seconds, switch_offered, switching, message"},
        RPCExamples{HelpExampleCli("getchainsplit", "")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            ChainstateManager& chainman{EnsureAnyChainman(request.context)};
            LOCK(cs_main);
            return SplitToJSON(QuidFindSplit(chainman), chainman.ActiveChain());
        },
    };
}

static RPCMethod switchchain()
{
    return RPCMethod{
        "switchchain",
        "The Switch button: move this node to the competing chain shown by getchainsplit (or to the chain ending in "
        "the given block), even if that undoes more blocks than the normal limits allow. Only do this if you are sure "
        "it is the right chain (check BitcoinTalk, other nodes, explorers). Payments in undone blocks go back to waiting.\n",
        {
            {"blockhash", RPCArg::Type::STR_HEX, RPCArg::Optional::OMITTED, "tip of the chain to switch to (default: the one getchainsplit shows)"},
        },
        RPCResult{RPCResult::Type::ANY, "", "same as getchainsplit, after the switch, plus height and tip"},
        RPCExamples{HelpExampleCli("switchchain", "")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            ChainstateManager& chainman{EnsureAnyChainman(request.context)};
            const CBlockIndex* target{nullptr};
            {
                LOCK(cs_main);
                if (!request.params[0].isNull()) {
                    target = chainman.m_blockman.LookupBlockIndex(ParseHashV(request.params[0], "blockhash"));
                    if (!target) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
                } else {
                    const auto info{QuidFindSplit(chainman)};
                    if (!info) throw JSONRPCError(RPC_MISC_ERROR, "No competing chain with more work is known");
                    target = info->tip;
                }
            }
            if (!QuidSwitchTo(chainman, target)) throw JSONRPCError(RPC_MISC_ERROR, "Switch did not finish (blocks may still be downloading; it continues as they arrive). Check getchainsplit.");
            LOCK(cs_main);
            UniValue r{SplitToJSON(QuidFindSplit(chainman), chainman.ActiveChain())};
            r.pushKV("height", chainman.ActiveChain().Height());
            r.pushKV("tip", chainman.ActiveChain().Tip()->GetBlockHash().GetHex());
            return r;
        },
    };
}

static RPCMethod readdata()
{
    return RPCMethod{
        "readdata",
        "Read the data (text, fingerprint, node announcement) saved in a transaction. Needs -txindex=1 unless the transaction is still waiting.\n",
        {{"txid", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "the transaction id"}},
        RPCResult{RPCResult::Type::ARR, "", "", {{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "text", "the data as text"},
            {RPCResult::Type::STR_HEX, "hex", "the data as hex (a fingerprint is shown here)"}}}}},
        RPCExamples{HelpExampleCli("readdata", "<txid>")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const node::NodeContext& node{EnsureAnyNodeContext(request.context)};
            ChainstateManager& chainman{EnsureChainman(node)};
            if (g_txindex) g_txindex->BlockUntilSyncedToCurrentChain();
            uint256 hash_block;
            const CTransactionRef tx{node::GetTransaction(nullptr, node.mempool.get(), Txid::FromUint256(ParseHashV(request.params[0], "txid")), chainman.m_blockman, hash_block)};
            if (!tx) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not found. Start the node with -txindex=1 (or put txindex=1 in quidcoin.conf).");
            UniValue r(UniValue::VARR);
            for (const CTxOut& o : tx->vout) {
                const CScript& spk{o.scriptPubKey};
                if (spk.empty() || spk[0] != OP_RETURN) continue;
                CScript::const_iterator pc{spk.begin() + 1};
                opcodetype op;
                std::vector<unsigned char> push, all;
                while (spk.GetOp(pc, op, push)) all.insert(all.end(), push.begin(), push.end());
                UniValue e(UniValue::VOBJ);
                e.pushKV("text", std::string(all.begin(), all.end()));
                e.pushKV("hex", HexStr(all));
                r.push_back(std::move(e));
            }
            return r;
        },
    };
}

static RPCMethod checkstamp()
{
    return RPCMethod{
        "checkstamp",
        "Check a file against a timestamp transaction (made with stampfile, senddata or the wallet window). "
        "For a private stamp give the .qdcsalt file too. Needs -txindex=1 unless the transaction is still waiting.\n",
        {
            {"path", RPCArg::Type::STR, RPCArg::Optional::NO, "full path of the file"},
            {"txid", RPCArg::Type::STR_HEX, RPCArg::Optional::NO, "the timestamp transaction id"},
            {"saltfile", RPCArg::Type::STR, RPCArg::Optional::OMITTED, "the .qdcsalt file (private stamps only)"},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::BOOL, "match", "true if the transaction holds this file's fingerprint"},
            {RPCResult::Type::STR_HEX, "fingerprint", "the file's fingerprint"},
            {RPCResult::Type::NUM_TIME, "blocktime", /*optional=*/true, "time of the block that holds it"},
            {RPCResult::Type::NUM, "height", /*optional=*/true, "height of that block"},
            {RPCResult::Type::STR, "message", "plain answer"}}},
        RPCExamples{HelpExampleCli("checkstamp", "C:\\docs\\contract.pdf <txid>")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const node::NodeContext& node{EnsureAnyNodeContext(request.context)};
            ChainstateManager& chainman{EnsureChainman(node)};
            std::vector<unsigned char> salt;
            if (!request.params[2].isNull()) {
                std::ifstream sf{static_cast<const std::filesystem::path&>(fs::u8path(request.params[2].get_str()))};
                if (!sf) throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot read the salt file");
                std::string line;
                while (std::getline(sf, line)) {
                    line = util::TrimString(line);
                    if (line.starts_with("salt:")) {
                        const std::string hex{util::TrimString(line.substr(5))};
                        if (hex.size() == 64 && IsHex(hex)) salt = ParseHex(hex);
                    }
                }
                if (salt.empty()) throw JSONRPCError(RPC_INVALID_PARAMETER, "No salt in the salt file");
            }
            std::ifstream f{static_cast<const std::filesystem::path&>(fs::u8path(request.params[0].get_str())), std::ios::binary};
            if (!f) throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot read the file");
            CSHA256 h;
            h.Write(salt.data(), salt.size());
            std::vector<char> buf(1 << 20);
            while (f) {
                f.read(buf.data(), buf.size());
                h.Write(reinterpret_cast<const unsigned char*>(buf.data()), f.gcount());
            }
            unsigned char out[32];
            h.Finalize(out);
            const std::vector<unsigned char> fp(out, out + 32);
            if (g_txindex) g_txindex->BlockUntilSyncedToCurrentChain();
            uint256 hash_block;
            const CTransactionRef tx{node::GetTransaction(nullptr, node.mempool.get(), Txid::FromUint256(ParseHashV(request.params[1], "txid")), chainman.m_blockman, hash_block)};
            if (!tx) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not found. Start the node with -txindex=1 (or put txindex=1 in quidcoin.conf).");
            bool match{false};
            for (const CTxOut& o : tx->vout) {
                const CScript& spk{o.scriptPubKey};
                if (spk.empty() || spk[0] != OP_RETURN) continue;
                CScript::const_iterator pc{spk.begin() + 1};
                opcodetype op;
                std::vector<unsigned char> push, all;
                while (spk.GetOp(pc, op, push)) all.insert(all.end(), push.begin(), push.end());
                if (all == fp) match = true;
            }
            UniValue r(UniValue::VOBJ);
            r.pushKV("match", match);
            r.pushKV("fingerprint", HexStr(fp));
            std::string msg{match ? "MATCH" : (salt.empty() ? "NO MATCH (for a private stamp, give the .qdcsalt file too)" : "NO MATCH")};
            if (match) {
                LOCK(cs_main);
                const CBlockIndex* bi{hash_block.IsNull() ? nullptr : chainman.m_blockman.LookupBlockIndex(hash_block)};
                if (bi) {
                    r.pushKV("blocktime", bi->GetBlockTime());
                    r.pushKV("height", bi->nHeight);
                    msg += strprintf(": this file existed at block %d (%s)", bi->nHeight, FormatISO8601DateTime(bi->GetBlockTime()));
                } else {
                    msg += ", but the transaction is not in a block yet";
                }
            }
            r.pushKV("message", msg);
            return r;
        },
    };
}

static RPCMethod sweepkeyfile()
{
    return RPCMethod{
        "sweepkeyfile",
        "Move all spendable coins held by the keys in a key file (CSV with a privkey column, e.g. my-50k-keys.csv, "
        "or one private key per line) to one address, e.g. a new address of your wallet. Coins that are not yet mature "
        "(mined less than 500 blocks ago) are left; run it again later for them. Payments are made in batches. "
        "Vault keys take about a second per coin to sign.\n",
        {
            {"file", RPCArg::Type::STR, RPCArg::Optional::NO, "the key file"},
            {"address", RPCArg::Type::STR, RPCArg::Optional::NO, "where to move the coins"},
            {"feerate", RPCArg::Type::NUM, RPCArg::Default{3}, "fee rate in sat/vB"},
            {"dryrun", RPCArg::Type::BOOL, RPCArg::Default{false}, "only count, do not send"},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::NUM, "keys", "keys read from the file"},
            {RPCResult::Type::NUM, "coins", "spendable coins found"},
            {RPCResult::Type::STR_AMOUNT, "amount", "their total"},
            {RPCResult::Type::NUM, "immature", "coins left because they are not mature yet"},
            {RPCResult::Type::ARR, "txids", "payments sent", {{RPCResult::Type::STR_HEX, "", ""}}},
        }},
        RPCExamples{HelpExampleCli("sweepkeyfile", "\"C:\\Quidcoin\\keys\\my-50k-keys.csv\" qd1r...")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            node::NodeContext& node{EnsureAnyNodeContext(request.context)};
            ChainstateManager& chainman{EnsureChainman(node)};
            const CTxDestination to_dest{DecodeDestination(request.params[1].get_str())};
            if (!IsValidDestination(to_dest)) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "invalid address");
            const CScript to{GetScriptForDestination(to_dest)};
            const int64_t feerate{request.params[2].isNull() ? 3 : request.params[2].getInt<int64_t>()};
            const bool dry{!request.params[3].isNull() && request.params[3].get_bool()};

            // Read keys: any field that is a 128-byte (Vault) or 32-byte (Fast) hex private key.
            std::ifstream in{request.params[0].get_str()};
            if (!in) throw JSONRPCError(RPC_INVALID_PARAMETER, "cannot open the key file");
            std::map<CScript, std::vector<unsigned char>> keys; // output script -> private key
            std::string line;
            while (std::getline(in, line)) {
                for (std::string field : util::SplitString(line, ",;\t ")) {
                    field = std::string{util::TrimStringView(field, " \t\r\n\"'")};
                    if (!IsHex(field)) continue;
                    std::vector<unsigned char> k{ParseHex(field)};
                    if (k.size() == PQ_SECKEY_SIZE) {
                        keys[PQScriptForProgram(PQSingleKeyProgram(std::span{k}.subspan(64, 64)))] = k;
                    } else if (k.size() == MLDSA_SEED_SIZE && line.find(field) != std::string::npos && field.size() == 64) {
                        std::vector<unsigned char> pk;
                        if (MLDSAPubKeyFromSeed(k, pk)) keys[MLDSAScriptForProgram(MLDSAKeyProgram(pk))] = k;
                    }
                }
            }
            if (keys.empty()) throw JSONRPCError(RPC_INVALID_PARAMETER, "no private keys found in the file");

            // Find their coins in the UTXO set.
            std::vector<std::pair<COutPoint, Coin>> found;
            int immature{0};
            int tip_height;
            {
                std::unique_ptr<CCoinsViewCursor> cursor;
                {
                    LOCK(cs_main);
                    Chainstate& cs{chainman.ActiveChainstate()};
                    cs.ForceFlushStateToDisk(/*wipe_cache=*/false);
                    cursor = cs.CoinsDB().Cursor();
                    tip_height = cs.m_chain.Height();
                }
                for (; cursor->Valid(); cursor->Next()) {
                    COutPoint op;
                    Coin coin;
                    if (!cursor->GetKey(op) || !cursor->GetValue(coin)) continue;
                    if (!keys.contains(coin.out.scriptPubKey)) continue;
                    if (node.mempool && node.mempool->isSpent(op)) continue; // already being moved
                    if (coin.IsCoinBase() && tip_height + 1 - int(coin.nHeight) < COINBASE_MATURITY) { ++immature; continue; }
                    found.emplace_back(op, coin);
                }
            }
            CAmount total{0};
            for (const auto& [op, c] : found) total += c.out.nValue;
            UniValue txids(UniValue::VARR);
            if (!dry) {
                // Batches small enough for the relay size limit (Vault signatures are ~30 KB each).
                size_t i{0};
                while (i < found.size()) {
                    CMutableTransaction mtx;
                    CAmount in_value{0};
                    int64_t est_vsize{60};
                    while (i < found.size() && mtx.vin.size() < 10) {
                        const auto& [op, coin] = found[i++];
                        mtx.vin.emplace_back(op);
                        in_value += coin.out.nValue;
                        est_vsize += IsMLDSAOutputScript(coin.out.scriptPubKey) ? 1360 : 7560;
                    }
                    const CAmount fee{est_vsize * feerate};
                    if (in_value <= fee) continue;
                    mtx.vout.emplace_back(in_value - fee, to);
                    // Sign each input.
                    for (size_t j = 0; j < mtx.vin.size(); ++j) {
                        const Coin& coin{std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.first == mtx.vin[j].prevout; })->second};
                        const CScript& spk{coin.out.scriptPubKey};
                        const auto& sk{keys.at(spk)};
                        const uint256 sighash{SignatureHash(spk, mtx, j, SIGHASH_ALL, coin.out.nValue, SigVersion::WITNESS_V0)};
                        std::vector<unsigned char> sig, pk;
                        if (sk.size() == MLDSA_SEED_SIZE) {
                            if (!MLDSAPubKeyFromSeed(sk, pk) || !MLDSASign(sk, sighash, sig)) throw JSONRPCError(RPC_INTERNAL_ERROR, "signing failed");
                        } else {
                            pk.assign(sk.begin() + 64, sk.end());
                            if (!PQSign(sk, sighash, sig)) throw JSONRPCError(RPC_INTERNAL_ERROR, "signing failed");
                        }
                        mtx.vin[j].scriptWitness.stack = {sig, pk};
                    }
                    std::string err;
                    const CTransactionRef tx{MakeTransactionRef(std::move(mtx))};
                    const node::TransactionError r{node::BroadcastTransaction(node, tx, err, /*max_tx_fee=*/0, node::TxBroadcast::MEMPOOL_AND_BROADCAST_TO_ALL, /*wait_callback=*/true)};
                    if (r != node::TransactionError::OK) throw JSONRPCError(RPC_TRANSACTION_ERROR, strprintf("payment %u failed: %s %s", txids.size() + 1, common::TransactionErrorString(r).original, err));
                    txids.push_back(tx->GetHash().GetHex());
                }
            }
            for (auto& [s, k] : keys) memory_cleanse(k.data(), k.size());
            UniValue r(UniValue::VOBJ);
            r.pushKV("keys", keys.size());
            r.pushKV("coins", found.size());
            r.pushKV("amount", ValueFromAmount(total));
            r.pushKV("immature", immature);
            r.pushKV("txids", txids);
            return r;
        },
    };
}

// ---- Wallet 0.5 tools (no consensus change) ----

namespace {
UniValue CallRpc(const JSONRPCRequest& request, const std::string& method, UniValue params)
{
    JSONRPCRequest req{request};
    req.strMethod = method;
    req.params = std::move(params);
    req.mode = JSONRPCRequest::EXECUTE;
    return tableRPC.execute(req);
}

//! A 128-byte Vault private key, given as hex or as a key file (the first 256-hex-character word in it).
std::vector<unsigned char> VaultKeyFromArg(const std::string& arg)
{
    std::string text{util::TrimString(arg)};
    if (!(text.size() == 256 && IsHex(text))) {
        std::ifstream f{static_cast<const std::filesystem::path&>(fs::u8path(text))};
        if (!f) throw JSONRPCError(RPC_INVALID_PARAMETER, "Give your vault private key (256 hex characters) or the path of your vault key file");
        std::string all{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
        text.clear();
        for (const std::string& w : util::SplitString(all, " \n\r\t,\"{}:")) {
            if (w.size() == 256 && IsHex(w)) { text = w; break; }
        }
        if (text.empty()) throw JSONRPCError(RPC_INVALID_PARAMETER, "No private key found in that key file");
    }
    return ParseHex(text);
}

UniValue SignVault(const JSONRPCRequest& request, const UniValue& keys, const std::string& hex, std::vector<unsigned char> sk)
{
    UniValue p(UniValue::VARR), privs(UniValue::VARR), sets(UniValue::VARR);
    privs.push_back(HexStr(sk));
    memory_cleanse(sk.data(), sk.size());
    sets.push_back(keys);
    p.push_back(hex);
    p.push_back(privs);
    p.push_back(sets);
    return CallRpc(request, "pqsignrawtransaction", p);
}

std::vector<unsigned char> FileFingerprint(const std::string& path, const UniValue& saltfile)
{
    std::vector<unsigned char> salt;
    if (!saltfile.isNull() && !saltfile.get_str().empty()) {
        std::ifstream sf{static_cast<const std::filesystem::path&>(fs::u8path(saltfile.get_str()))};
        if (!sf) throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot read the salt file");
        std::string line;
        while (std::getline(sf, line)) {
            line = util::TrimString(line);
            if (line.starts_with("salt:")) {
                const std::string hex{util::TrimString(line.substr(5))};
                if (hex.size() == 64 && IsHex(hex)) salt = ParseHex(hex);
            }
        }
        if (salt.empty()) throw JSONRPCError(RPC_INVALID_PARAMETER, "No salt in the salt file");
    }
    std::ifstream f{static_cast<const std::filesystem::path&>(fs::u8path(path)), std::ios::binary};
    if (!f) throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot read the file");
    CSHA256 h;
    h.Write(salt.data(), salt.size());
    std::vector<char> buf(1 << 20);
    while (f) {
        f.read(buf.data(), buf.size());
        h.Write(reinterpret_cast<const unsigned char*>(buf.data()), f.gcount());
    }
    std::vector<unsigned char> out(32);
    h.Finalize(out.data());
    return out;
}

//! The 3 public keys as one text: "pk1,pk2,pk3" (commas or spaces), or a JSON list.
UniValue KeysFromArg(const UniValue& v)
{
    if (v.isArray()) return v;
    UniValue a(UniValue::VARR);
    for (const std::string& w : util::SplitString(v.get_str(), " ,;\n\r\t[]\"")) {
        if (!w.empty()) a.push_back(w);
    }
    if (a.size() != 3) throw JSONRPCError(RPC_INVALID_PARAMETER, "Give exactly 3 public keys, separated by commas, in the same order as when the vault was made");
    return a;
}

std::string UriEncode(const std::string& in)
{
    std::string out;
    for (const unsigned char c : in) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '~') out += char(c);
        else out += strprintf("%%%02X", c);
    }
    return out;
}
} // namespace

static RPCMethod sharedvaultpay()
{
    return RPCMethod{
        "sharedvaultpay",
        "Start a payment from a 2-of-3 shared vault (also used for escrow: buyer, seller, judge). "
        "Finds the vault's coins, makes the payment and adds YOUR signature. Pass the result (hex) to a second vault owner, "
        "who finishes it with sharedvaultsign. Fee: about 3 satoshi per byte.\n",
        {
            {"pubkeys", RPCArg::Type::STR, RPCArg::Optional::NO, "the 3 public keys separated by commas (pk1,pk2,pk3), same order as when the vault was made"},
            {"address", RPCArg::Type::STR, RPCArg::Optional::NO, "who gets the coins"},
            {"amount", RPCArg::Type::STR, RPCArg::Optional::NO, "amount in QDC, or \"all\" (everything in the vault, minus the fee)"},
            {"mykey", RPCArg::Type::STR, RPCArg::Optional::NO, "your vault private key (hex) or the path of your vault key file"},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "vault", "the vault address"},
            {RPCResult::Type::STR_AMOUNT, "amount", "amount paid"},
            {RPCResult::Type::STR_AMOUNT, "fee", "fee"},
            {RPCResult::Type::STR_HEX, "hex", "the payment with your signature: give it to a second owner"},
            {RPCResult::Type::BOOL, "complete", "true only if it is already fully signed"}}},
        RPCExamples{HelpExampleCli("sharedvaultpay", "pk1,pk2,pk3 qd1z... all C:\\Quidcoin\\my-vault-key.txt")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const UniValue keys{KeysFromArg(request.params[0])};
            std::vector<unsigned char> sk{VaultKeyFromArg(request.params[3].get_str())};
            UniValue mp(UniValue::VARR);
            mp.push_back(keys);
            const std::string vault{CallRpc(request, "pqcreatemultisig", mp)["address"].get_str()};
            UniValue sp(UniValue::VARR), descs(UniValue::VARR);
            descs.push_back("addr(" + vault + ")");
            sp.push_back("start");
            sp.push_back(descs);
            const UniValue scan{CallRpc(request, "scantxoutset", sp)};
            UniValue ins(UniValue::VARR);
            CAmount total{0};
            for (const UniValue& u : scan["unspents"].getValues()) {
                UniValue x(UniValue::VOBJ);
                x.pushKV("txid", u["txid"]);
                x.pushKV("vout", u["vout"]);
                ins.push_back(x);
                total += AmountFromValue(u["amount"]);
            }
            if (ins.empty()) throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "The vault " + vault + " has no coins (or they are not confirmed yet)");
            // One full 2-of-3 witness (~15,000 vbytes); later inputs from the same vault share it (block 5555 rule).
            const CAmount fee{45600 + CAmount(ins.size() - 1) * 600 + 1200};
            const std::string amt{util::TrimString(request.params[2].get_str())};
            const bool all{ToLower(amt) == "all"};
            const CAmount want{all ? total - fee : AmountFromValue(UniValue(UniValue::VNUM, amt))};
            if (want <= 0 || total < want + fee) throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, strprintf("Not enough in the vault (%s QDC, fee %s QDC)", FormatMoney(total), FormatMoney(fee)));
            UniValue outs(UniValue::VARR), o1(UniValue::VOBJ), o2(UniValue::VOBJ);
            o1.pushKV(request.params[1].get_str(), ValueFromAmount(want));
            outs.push_back(o1);
            const CAmount change{total - want - fee};
            if (change > 100000) { o2.pushKV(vault, ValueFromAmount(change)); outs.push_back(o2); }
            UniValue cp(UniValue::VARR);
            cp.push_back(ins);
            cp.push_back(outs);
            const std::string raw{CallRpc(request, "createrawtransaction", cp).get_str()};
            const UniValue sig{SignVault(request, keys, raw, std::move(sk))};
            UniValue r(UniValue::VOBJ);
            r.pushKV("vault", vault);
            r.pushKV("amount", ValueFromAmount(want));
            r.pushKV("fee", ValueFromAmount(total - want - (change > 100000 ? change : 0)));
            r.pushKV("hex", sig["hex"]);
            r.pushKV("complete", sig["complete"]);
            return r;
        },
    };
}

static RPCMethod sharedvaultsign()
{
    return RPCMethod{
        "sharedvaultsign",
        "Second owner of a 2-of-3 shared vault (or escrow): add your signature to a payment started with sharedvaultpay, "
        "and send it to the network when it is complete.\n",
        {
            {"pubkeys", RPCArg::Type::STR, RPCArg::Optional::NO, "the 3 public keys separated by commas (pk1,pk2,pk3), same order as when the vault was made"},
            {"hex", RPCArg::Type::STR, RPCArg::Optional::NO, "the payment you received (hex), or the path of a file holding it"},
            {"mykey", RPCArg::Type::STR, RPCArg::Optional::NO, "your vault private key (hex) or the path of your vault key file"},
            {"send", RPCArg::Type::BOOL, RPCArg::Default{true}, "send it when complete"},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::BOOL, "complete", "true if both signatures are there"},
            {RPCResult::Type::STR_HEX, "txid", /*optional=*/true, "set when it was sent"},
            {RPCResult::Type::STR_HEX, "hex", "the payment"}}},
        RPCExamples{HelpExampleCli("sharedvaultsign", "pk1,pk2,pk3 C:\\Quidcoin\\payment.txt C:\\Quidcoin\\my-vault-key.txt")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            std::string hex{util::TrimString(request.params[1].get_str())};
            if (!IsHex(hex)) {
                std::ifstream f{static_cast<const std::filesystem::path&>(fs::u8path(hex))};
                if (!f) throw JSONRPCError(RPC_INVALID_PARAMETER, "Give the payment hex or the path of a file holding it");
                std::string all{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
                hex.clear();
                for (const std::string& w : util::SplitString(all, " \n\r\t,\"{}:")) {
                    if (w.size() > hex.size() && IsHex(w)) hex = w;
                }
            }
            const UniValue sig{SignVault(request, KeysFromArg(request.params[0]), hex, VaultKeyFromArg(request.params[2].get_str()))};
            UniValue r(UniValue::VOBJ);
            r.pushKV("complete", sig["complete"]);
            if (sig["complete"].get_bool() && (request.params[3].isNull() || request.params[3].get_bool())) {
                UniValue p(UniValue::VARR);
                p.push_back(sig["hex"]);
                r.pushKV("txid", CallRpc(request, "sendrawtransaction", p));
            }
            r.pushKV("hex", sig["hex"]);
            return r;
        },
    };
}

static RPCMethod findstamp()
{
    return RPCMethod{
        "findstamp",
        "Certificate check: search the whole chain for a file's fingerprint (no transaction id needed). "
        "Shows every transaction that holds it, oldest first. For a private stamp give the .qdcsalt file too. "
        "Works without -txindex. Takes a few seconds on a long chain.\n",
        {
            {"file", RPCArg::Type::STR, RPCArg::Optional::NO, "full path of the file, or a 64-character fingerprint"},
            {"saltfile", RPCArg::Type::STR, RPCArg::Default{""}, "the .qdcsalt file (private stamps only)"},
            {"from_height", RPCArg::Type::NUM, RPCArg::Default{0}, "start the search at this block"},
        },
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR_HEX, "fingerprint", "the fingerprint searched for"},
            {RPCResult::Type::BOOL, "found", "true if it is in the chain"},
            {RPCResult::Type::ARR, "stamps", "", {{RPCResult::Type::OBJ, "", "", {
                {RPCResult::Type::STR_HEX, "txid", "transaction"},
                {RPCResult::Type::NUM, "height", "block height"},
                {RPCResult::Type::NUM_TIME, "blocktime", "block time"},
                {RPCResult::Type::STR, "time", "block time as text (UTC)"}}}}},
            {RPCResult::Type::STR, "message", "plain answer"}}},
        RPCExamples{HelpExampleCli("findstamp", "C:\\docs\\contract.pdf")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const node::NodeContext& node{EnsureAnyNodeContext(request.context)};
            ChainstateManager& chainman{EnsureChainman(node)};
            const std::string arg{request.params[0].get_str()};
            std::vector<unsigned char> fp;
            if (arg.size() == 64 && IsHex(arg) && !fs::exists(fs::u8path(arg))) {
                fp = ParseHex(arg);
            } else {
                fp = FileFingerprint(arg, request.params[1]);
            }
            const int from{request.params[2].isNull() ? 0 : std::max(0, request.params[2].getInt<int>())};
            std::vector<const CBlockIndex*> blocks;
            {
                LOCK(cs_main);
                const CChain& chain{chainman.ActiveChain()};
                for (int h = from; h <= chain.Height(); ++h) blocks.push_back(chain[h]);
            }
            UniValue stamps(UniValue::VARR);
            for (const CBlockIndex* bi : blocks) {
                CBlock block;
                if (!chainman.m_blockman.ReadBlock(block, *bi)) continue; // pruned
                for (const CTransactionRef& tx : block.vtx) {
                    for (const CTxOut& o : tx->vout) {
                        const CScript& spk{o.scriptPubKey};
                        if (spk.size() < 33 || spk[0] != OP_RETURN) continue;
                        CScript::const_iterator pc{spk.begin() + 1};
                        opcodetype op;
                        std::vector<unsigned char> push, all;
                        while (spk.GetOp(pc, op, push)) all.insert(all.end(), push.begin(), push.end());
                        if (all != fp) continue;
                        UniValue e(UniValue::VOBJ);
                        e.pushKV("txid", tx->GetHash().GetHex());
                        e.pushKV("height", bi->nHeight);
                        e.pushKV("blocktime", bi->GetBlockTime());
                        e.pushKV("time", FormatISO8601DateTime(bi->GetBlockTime()));
                        stamps.push_back(std::move(e));
                        break;
                    }
                }
            }
            UniValue r(UniValue::VOBJ);
            r.pushKV("fingerprint", HexStr(fp));
            r.pushKV("found", !stamps.empty());
            std::string msg;
            if (stamps.empty()) {
                msg = request.params[1].isNull() || request.params[1].get_str().empty()
                    ? "NOT FOUND: this fingerprint is not in the chain (for a private stamp, give the .qdcsalt file too)"
                    : "NOT FOUND: this salted fingerprint is not in the chain";
            } else {
                msg = strprintf("FOUND: this file existed at block %d (%s UTC), transaction %s",
                                stamps[0]["height"].getInt<int>(), stamps[0]["time"].get_str(), stamps[0]["txid"].get_str());
                if (stamps.size() > 1) msg += strprintf(" (stamped %u times; the first counts)", stamps.size());
            }
            r.pushKV("stamps", std::move(stamps));
            r.pushKV("message", msg);
            return r;
        },
    };
}

static RPCMethod paymentrequest()
{
    return RPCMethod{
        "paymentrequest",
        "Make a payment request link (quidcoin:...) to send or show as a QR code. "
        "The wallet window does the same in Receive (with the QR code).\n",
        {
            {"address", RPCArg::Type::STR, RPCArg::Optional::NO, "your address (qd1z or qd1r)"},
            {"amount", RPCArg::Type::AMOUNT, RPCArg::Default{0}, "amount in QDC (0 = payer chooses)"},
            {"label", RPCArg::Type::STR, RPCArg::Default{""}, "your name or shop name"},
            {"message", RPCArg::Type::STR, RPCArg::Default{""}, "what it is for"},
        },
        RPCResult{RPCResult::Type::STR, "", "the payment request link"},
        RPCExamples{HelpExampleCli("paymentrequest", "qd1r... 2.5 \"Ravi Tea Stall\" \"2 cups\"")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            const std::string addr{request.params[0].get_str()};
            const CScript script{GetScriptForDestination(DecodeDestination(addr))};
            if (!IsPQOutputScript(script) && !IsMLDSAOutputScript(script)) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Give a Quidcoin address (qd1z or qd1r)");
            std::string uri{"quidcoin:" + addr};
            std::vector<std::string> q;
            if (!request.params[1].isNull()) {
                const CAmount a{AmountFromValue(request.params[1], /*decimals=*/8)};
                if (a > 0) q.push_back("amount=" + FormatMoney(a));
            }
            if (!request.params[2].isNull() && !request.params[2].get_str().empty()) q.push_back("label=" + UriEncode(request.params[2].get_str()));
            if (!request.params[3].isNull() && !request.params[3].get_str().empty()) q.push_back("message=" + UriEncode(request.params[3].get_str()));
            for (size_t i = 0; i < q.size(); ++i) uri += (i ? "&" : "?") + q[i];
            return uri;
        },
    };
}

void RegisterPQRPCCommands(CRPCTable& t)
{
    static const CRPCCommand commands[]{
        {"quidcoin", &pqgetnewkey},
        {"quidcoin", &pqcreatemultisig},
        {"quidcoin", &pqsignrawtransaction},
        {"quidcoin", &getcanaryinfo},
        {"quidcoin", &sweepkeyfile},
        {"quidcoin", &getchainsplit},
        {"quidcoin", &switchchain},
        {"quidcoin", &checkstamp},
        {"quidcoin", &readdata},
        {"quidcoin", &sharedvaultpay},
        {"quidcoin", &sharedvaultsign},
        {"quidcoin", &findstamp},
        {"quidcoin", &paymentrequest},
    };
    for (const auto& c : commands) t.appendCommand(c.name, &c);
}
