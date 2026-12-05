// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <script/pqsig.h>

#include <crypto/sha256.h>

#include <slh_dsa.h>

#include <cstring>
#include <string_view>

namespace {
constexpr std::string_view PQ_CONTEXT{"Quidcoin"};

const uint8_t* Ctx() { return reinterpret_cast<const uint8_t*>(PQ_CONTEXT.data()); }

uint256 TaggedProgram(std::string_view tag, std::span<const unsigned char> data)
{
    uint256 out;
    CSHA256().Write(reinterpret_cast<const unsigned char*>(tag.data()), tag.size()).Write(data.data(), data.size()).Finalize(out.begin());
    return out;
}
} // namespace

bool PQVerify(std::span<const unsigned char> sig, const uint256& hash, std::span<const unsigned char> pubkey)
{
    if (sig.size() != PQ_SIG_SIZE || pubkey.size() != PQ_PUBKEY_SIZE) return false;
    return slh_verify(hash.begin(), hash.size(), sig.data(), sig.size(), Ctx(), PQ_CONTEXT.size(), pubkey.data(), &slh_dsa_sha2_256s) == 1;
}

uint256 PQSingleKeyProgram(std::span<const unsigned char> pubkey)
{
    return TaggedProgram("Quidcoin/pq-key", pubkey);
}

uint256 PQMultisigProgram(std::span<const unsigned char> pk1, std::span<const unsigned char> pk2, std::span<const unsigned char> pk3)
{
    std::vector<unsigned char> all(pk1.begin(), pk1.end());
    all.insert(all.end(), pk2.begin(), pk2.end());
    all.insert(all.end(), pk3.begin(), pk3.end());
    return TaggedProgram("Quidcoin/pq-2of3", all);
}

CScript PQScriptForProgram(const uint256& program)
{
    return CScript() << OP_2 << std::vector<unsigned char>(program.begin(), program.end());
}

bool IsPQOutputScript(const CScript& script)
{
    return script.size() == 34 && script[0] == OP_2 && script[1] == 0x20;
}
