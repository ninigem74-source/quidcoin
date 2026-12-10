// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Key generation and signing (not needed for consensus; kept out of the consensus library).

#include <script/pqsig.h>

#include <crypto/hmac_sha512.h>
#include <random.h>
#include <support/cleanse.h>

#include <slh_dsa.h>
#include <mldsa_native.h>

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

bool PQKeyFromSecret(std::span<const unsigned char> secret, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey)
{
    if (secret.size() != 32) return false;
    static constexpr std::string_view TAG{"Quidcoin/pq-hd"};
    unsigned char buf[128];
    for (unsigned char i = 0; i < 2; ++i) {
        CHMAC_SHA512(reinterpret_cast<const unsigned char*>(TAG.data()), TAG.size()).Write(&i, 1).Write(secret.data(), secret.size()).Finalize(buf + 64 * i);
    }
    pubkey.assign(PQ_PUBKEY_SIZE, 0);
    seckey.assign(PQ_SECKEY_SIZE, 0);
    // n = 32 for SLH-DSA-SHA2-256s: SK.seed = buf[0..32), SK.prf = buf[32..64), PK.seed = buf[64..96)
    const int r = slh_keygen_internal(seckey.data(), pubkey.data(), buf, buf + 32, buf + 64, &slh_dsa_sha2_256s);
    memory_cleanse(buf, sizeof(buf));
    return r == 0;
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


bool MLDSAPubKeyFromSeed(std::span<const unsigned char> seed, std::vector<unsigned char>& pubkey)
{
    if (seed.size() != MLDSA_SEED_SIZE) return false;
    std::vector<unsigned char> sk(MLDSA_SECRETKEYBYTES(65));
    pubkey.assign(MLDSA_PUBKEY_SIZE, 0);
    const int r = quid_mldsa_keypair_internal(pubkey.data(), sk.data(), seed.data());
    memory_cleanse(sk.data(), sk.size());
    return r == 0;
}

bool MLDSAKeyGen(std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seed)
{
    seed.assign(MLDSA_SEED_SIZE, 0);
    GetStrongRandBytes(seed);
    return MLDSAPubKeyFromSeed(seed, pubkey);
}

bool MLDSAKeyFromSecret(std::span<const unsigned char> secret, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seed)
{
    if (secret.size() != 32) return false;
    static constexpr std::string_view TAG{"Quidcoin/mldsa-hd"};
    unsigned char buf[64];
    CHMAC_SHA512(reinterpret_cast<const unsigned char*>(TAG.data()), TAG.size()).Write(secret.data(), secret.size()).Finalize(buf);
    seed.assign(buf, buf + MLDSA_SEED_SIZE);
    memory_cleanse(buf, sizeof(buf));
    return MLDSAPubKeyFromSeed(seed, pubkey);
}

bool MLDSASign(std::span<const unsigned char> seed, const uint256& hash, std::vector<unsigned char>& sig)
{
    if (seed.size() != MLDSA_SEED_SIZE) return false;
    std::vector<unsigned char> sk(MLDSA_SECRETKEYBYTES(65));
    std::vector<unsigned char> pk(MLDSA_PUBKEY_SIZE);
    if (quid_mldsa_keypair_internal(pk.data(), sk.data(), seed.data()) != 0) return false;
    // FIPS 204 pure ML-DSA: the message is prefixed with 0x00 || len(ctx) || ctx.
    std::vector<unsigned char> pre{0x00, static_cast<unsigned char>(PQ_CONTEXT.size())};
    pre.insert(pre.end(), PQ_CONTEXT.begin(), PQ_CONTEXT.end());
    unsigned char rnd[32]; // hedged signing: fresh randomness
    GetStrongRandBytes(rnd);
    sig.assign(MLDSA_SIG_SIZE, 0);
    const int r = quid_mldsa_signature_internal(sig.data(), hash.begin(), hash.size(), pre.data(), pre.size(), rnd, sk.data(), /*externalmu=*/0);
    memory_cleanse(rnd, sizeof(rnd));
    memory_cleanse(sk.data(), sk.size());
    if (r != 0) return false;
    return MLDSAVerify(sig, hash, pk); // check our own signature before handing it out
}
