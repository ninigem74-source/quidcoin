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
#include <support/cleanse.h>
#include <util/strencodings.h>
#include <util/string.h>
#include <util/translation.h>
#include <common/messages.h>
#include <consensus/consensus.h>
#include <node/transaction.h>
#include <txdb.h>
#include <txmempool.h>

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
            for (unsigned i = 0; i < mtx.vin.size(); ++i) {
                const Coin& coin{coins.at(mtx.vin[i].prevout)};
                if (coin.IsSpent()) throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("input %u not found or already spent", i));
                const CScript& spk{coin.out.scriptPubKey};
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

void RegisterPQRPCCommands(CRPCTable& t)
{
    static const CRPCCommand commands[]{
        {"quidcoin", &pqgetnewkey},
        {"quidcoin", &pqcreatemultisig},
        {"quidcoin", &pqsignrawtransaction},
        {"quidcoin", &getcanaryinfo},
        {"quidcoin", &sweepkeyfile},
    };
    for (const auto& c : commands) t.appendCommand(c.name, &c);
}
