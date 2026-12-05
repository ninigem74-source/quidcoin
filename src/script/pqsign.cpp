// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Key generation and signing (not needed for consensus; kept out of the consensus library).

#include <script/pqsig.h>

#include <random.h>
#include <support/cleanse.h>

#include <slh_dsa.h>

#include <algorithm>
#include <string_view>

namespace {
constexpr std::string_view PQ_CONTEXT{"Quidcoin"};
int StrongRandom(uint8_t* out, size_t len)
{
    // GetStrongRandBytes gives at most 32 bytes per call.
    while (len > 0) {
        const size_t n{std::min<size_t>(len, 32)};
        GetStrongRandBytes(std::span<unsigned char>{out, n});
        out += n;
        len -= n;
    }
    return 0;
}
const uint8_t* Ctx() { return reinterpret_cast<const uint8_t*>(PQ_CONTEXT.data()); }
} // namespace

bool PQKeyGen(std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey)
{
    static_assert(PQ_PUBKEY_SIZE == 64 && PQ_SECKEY_SIZE == 128 && PQ_SIG_SIZE == 29792);
    pubkey.assign(slh_pk_sz(&slh_dsa_sha2_256s), 0);
    seckey.assign(slh_sk_sz(&slh_dsa_sha2_256s), 0);
    if (pubkey.size() != PQ_PUBKEY_SIZE || seckey.size() != PQ_SECKEY_SIZE) return false;
    return slh_keygen(seckey.data(), pubkey.data(), StrongRandom, &slh_dsa_sha2_256s) == 0;
}

bool PQSign(std::span<const unsigned char> seckey, const uint256& hash, std::vector<unsigned char>& sig)
{
    if (seckey.size() != PQ_SECKEY_SIZE) return false;
    unsigned char addrnd[32]; // hedged signing: fresh randomness mixed in (FIPS 205)
    GetStrongRandBytes(addrnd);
    sig.assign(PQ_SIG_SIZE, 0);
    const size_t len = slh_sign(sig.data(), hash.begin(), hash.size(), Ctx(), PQ_CONTEXT.size(), seckey.data(), addrnd, &slh_dsa_sha2_256s);
    memory_cleanse(addrnd, sizeof(addrnd));
    if (len != PQ_SIG_SIZE) return false;
    // Check our own signature before handing it out (guards against faults).
    return PQVerify(sig, hash, seckey.subspan(64, 64));
}

