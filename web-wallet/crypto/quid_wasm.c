// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// The node's own SLH-DSA and ML-DSA code, compiled for the browser. This file only passes data in and
// out; it mirrors src/script/pqsig.cpp and src/script/pqsign.cpp. It has no imports: randomness and
// input come from JavaScript through the fixed buffers below.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <mldsa_native.h>
#include <slh_dsa.h>

#define EXPORT(name) __attribute__((export_name(#name)))

static const uint8_t CTX[8] = {'Q', 'u', 'i', 'd', 'c', 'o', 'i', 'n'};

static uint8_t g_in[128];    // secret key material (Vault 96 or 128 bytes, Fast 32 bytes)
static uint8_t g_hash[32];   // the 32-byte digest to sign or check
static uint8_t g_rnd[32];    // fresh randomness for hedged signing
static uint8_t g_pk[1952];   // public key
static uint8_t g_sk[4032];   // expanded secret key
static uint8_t g_sig[29792]; // signature

EXPORT(p_in) uint8_t* p_in(void) { return g_in; }
EXPORT(p_hash) uint8_t* p_hash(void) { return g_hash; }
EXPORT(p_rnd) uint8_t* p_rnd(void) { return g_rnd; }
EXPORT(p_pk) uint8_t* p_pk(void) { return g_pk; }
EXPORT(p_sk) uint8_t* p_sk(void) { return g_sk; }
EXPORT(p_sig) uint8_t* p_sig(void) { return g_sig; }

EXPORT(wipe) void wipe(void)
{
    volatile uint8_t* p = g_in;
    for (size_t i = 0; i < sizeof(g_in); ++i) p[i] = 0;
    p = g_sk;
    for (size_t i = 0; i < sizeof(g_sk); ++i) p[i] = 0;
    p = g_rnd;
    for (size_t i = 0; i < sizeof(g_rnd); ++i) p[i] = 0;
}

// Vault: in = SK.seed || SK.prf || PK.seed (96 bytes); out: sk (128 bytes), pk (64 bytes).
EXPORT(vault_keygen) int vault_keygen(void)
{
    return slh_keygen_internal(g_sk, g_pk, g_in, g_in + 32, g_in + 64, &slh_dsa_sha2_256s);
}

EXPORT(vault_verify) int vault_verify(void)
{
    return slh_verify(g_hash, 32, g_sig, sizeof(g_sig), CTX, sizeof(CTX), g_pk, &slh_dsa_sha2_256s) == 1;
}

// Vault: in = 128-byte secret key.
EXPORT(vault_sign) int vault_sign(void)
{
    if (slh_sign(g_sig, g_hash, 32, CTX, sizeof(CTX), g_in, g_rnd, &slh_dsa_sha2_256s) != sizeof(g_sig)) return 0;
    memcpy(g_pk, g_in + 64, 64);
    return vault_verify();
}

// Fast: in = 32-byte seed; out: pk (1952 bytes).
EXPORT(fast_keygen) int fast_keygen(void)
{
    return quid_mldsa_keypair_internal(g_pk, g_sk, g_in);
}

EXPORT(fast_verify) int fast_verify(void)
{
    return quid_mldsa_verify(g_sig, g_hash, 32, CTX, sizeof(CTX), g_pk) == 0;
}

EXPORT(fast_sign) int fast_sign(void)
{
    uint8_t pre[2 + sizeof(CTX)] = {0x00, sizeof(CTX)};
    memcpy(pre + 2, CTX, sizeof(CTX));
    if (fast_keygen() != 0) return 0;
    if (quid_mldsa_signature_internal(g_sig, g_hash, 32, pre, sizeof(pre), g_rnd, g_sk, /*externalmu=*/0) != 0) return 0;
    return fast_verify();
}

void* memcpy(void* d, const void* s, size_t n) { return __builtin_memcpy(d, s, n); }
void* memmove(void* d, const void* s, size_t n) { return __builtin_memmove(d, s, n); }
void* memset(void* d, int c, size_t n) { return __builtin_memset(d, c, n); }
int memcmp(const void* a, const void* b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n; --n, ++x, ++y) {
        if (*x != *y) return *x - *y;
    }
    return 0;
}
