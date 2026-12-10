// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_SCRIPT_PQSIG_H
#define BITCOIN_SCRIPT_PQSIG_H

#include <script/script.h>
#include <uint256.h>

#include <cstddef>
#include <span>
#include <vector>

/**
 * Quidcoin post-quantum signatures: SLH-DSA-SHA2-256s (FIPS 205, security category 5),
 * "pure" mode with the context string "Quidcoin" (so signatures cannot be reused in other systems).
 *
 * Output type (the only spendable kind): witness version 2, 32-byte program.
 *   single key : program = SHA256("Quidcoin/pq-key"  || pubkey)          witness = [sig, pubkey]
 *   2-of-3     : program = SHA256("Quidcoin/pq-2of3" || pk1 || pk2 || pk3) witness = [sig1, sig2, sig3, pk1, pk2, pk3]
 *                (exactly two of sig1..sig3 present, the third empty)
 * Each signature signs the BIP143 (segwit v0) SIGHASH_ALL digest with scriptCode = OP_2 <program>.
 */
static constexpr size_t PQ_PUBKEY_SIZE{64};
static constexpr size_t PQ_SECKEY_SIZE{128};
static constexpr size_t PQ_SIG_SIZE{29792};

bool PQKeyGen(std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey);
/** Deterministic key pair from 32 secret bytes (used by the HD wallet: the secret is a BIP32-derived private key).
 *  SK.seed || SK.prf || PK.seed = HMAC-SHA512("Quidcoin/pq-hd", 0x00 || secret) || first 32 bytes of HMAC-SHA512("Quidcoin/pq-hd", 0x01 || secret). */
bool PQKeyFromSecret(std::span<const unsigned char> secret, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seckey);
bool PQSign(std::span<const unsigned char> seckey, const uint256& hash, std::vector<unsigned char>& sig);
bool PQVerify(std::span<const unsigned char> sig, const uint256& hash, std::span<const unsigned char> pubkey);

uint256 PQSingleKeyProgram(std::span<const unsigned char> pubkey);
uint256 PQMultisigProgram(std::span<const unsigned char> pk1, std::span<const unsigned char> pk2, std::span<const unsigned char> pk3);
CScript PQScriptForProgram(const uint256& program);
/** True for the Quidcoin post-quantum output script OP_2 <32 bytes>. */
bool IsPQOutputScript(const CScript& script);

/**
 * Quidcoin "Fast" addresses (from the block-3000 update): ML-DSA-65 (FIPS 204, security category 3),
 * pure mode, context string "Quidcoin". Much smaller and faster than SLH-DSA ("Vault" addresses).
 * Output: witness version 3, 32-byte program = SHA256("Quidcoin/mldsa-key" || pubkey); witness = [sig, pubkey].
 * The signature signs the same BIP143 SIGHASH_ALL digest, with scriptCode = OP_3 <program>.
 * The secret key Quidcoin stores is the 32-byte ML-DSA key generation seed.
 */
static constexpr size_t MLDSA_PUBKEY_SIZE{1952};
static constexpr size_t MLDSA_SEED_SIZE{32};
static constexpr size_t MLDSA_SIG_SIZE{3309};

bool MLDSAVerify(std::span<const unsigned char> sig, const uint256& hash, std::span<const unsigned char> pubkey);
bool MLDSAKeyGen(std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seed);
/** Public key for a 32-byte seed. */
bool MLDSAPubKeyFromSeed(std::span<const unsigned char> seed, std::vector<unsigned char>& pubkey);
/** Deterministic seed from 32 secret bytes (HD wallet): first 32 bytes of HMAC-SHA512("Quidcoin/mldsa-hd", secret). */
bool MLDSAKeyFromSecret(std::span<const unsigned char> secret, std::vector<unsigned char>& pubkey, std::vector<unsigned char>& seed);
bool MLDSASign(std::span<const unsigned char> seed, const uint256& hash, std::vector<unsigned char>& sig);
uint256 MLDSAKeyProgram(std::span<const unsigned char> pubkey);
CScript MLDSAScriptForProgram(const uint256& program);
/** True for the Quidcoin Fast (ML-DSA) output script OP_3 <32 bytes>. */
bool IsMLDSAOutputScript(const CScript& script);
/** The built-in ML-DSA canary (trap) public key: 1952 bytes made from SHA-512 of a public text, so nobody
 *  has its secret key. Spending coins locked to it proves ML-DSA is broken (see validation). */
std::vector<unsigned char> MLDSACanaryPubKey();
CScript MLDSACanaryScript();

#endif // BITCOIN_SCRIPT_PQSIG_H
