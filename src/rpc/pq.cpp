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

#include <map>
#include <optional>
#include <vector>

namespace {
std::string AddressForProgram(const uint256& program)
{
    return EncodeDestination(WitnessUnknown{2, std::vector<unsigned char>(program.begin(), program.end())});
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
        "The node does NOT store the private key. Write it down and keep it safe: anyone with it can spend the coins, and if you lose it the coins are gone.\n",
        {},
        RPCResult{RPCResult::Type::OBJ, "", "", {
            {RPCResult::Type::STR, "address", "the address to receive coins"},
            {RPCResult::Type::STR_HEX, "pubkey", "public key (64 bytes)"},
            {RPCResult::Type::STR_HEX, "privkey", "PRIVATE key (128 bytes). Keep secret."},
        }},
        RPCExamples{HelpExampleCli("pqgetnewkey", "")},
        [](const RPCMethod& self, const JSONRPCRequest& request) -> UniValue {
            std::vector<unsigned char> pk, sk;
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
            for (const UniValue& k : request.params[1].get_array().getValues()) sks.push_back(ParseFixedHex(k, PQ_SECKEY_SIZE, "privkey"));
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
            static const char* names[]{"C1 single key", "C2 2-of-3", "C3 program hash"};
            UniValue r(UniValue::VARR);
            const auto scripts{QuidcoinCanaryScripts()};
            for (size_t i = 0; i < scripts.size(); ++i) {
                uint256 program;
                std::copy(scripts[i].begin() + 2, scripts[i].end(), program.begin());
                UniValue o(UniValue::VOBJ);
                o.pushKV("name", names[i]);
                o.pushKV("address", AddressForProgram(program));
                o.pushKV("scriptPubKey", HexStr(scripts[i]));
                r.push_back(std::move(o));
            }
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
    };
    for (const auto& c : commands) t.appendCommand(c.name, &c);
}
