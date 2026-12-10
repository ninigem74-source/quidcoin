// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CONSENSUS_POWALGO_H
#define BITCOIN_CONSENSUS_POWALGO_H

#include <consensus/params.h>

#include <cstdint>

/**
 * Quidcoin dual mining (from Consensus::Params::nQuidForkHeight on).
 * A block's version says which proof of work it uses: bit 8 (0x100) set = SHA-256d (the same
 * double SHA-256 as Bitcoin, so stock Bitcoin ASICs such as a Bitaxe can mine it), clear = RandomX.
 * Before the switch-over every block is RandomX, whatever its version says.
 * Bit 8 is outside the BIP320 version-rolling mask (0x1fffe000) that ASICs may change.
 */
static constexpr int32_t QUID_SHA256D_VERSION_BIT{0x100};

enum class PowAlgo : int { RANDOMX = 0, SHA256D = 1 };

inline PowAlgo GetPowAlgo(int32_t version, int height, const Consensus::Params& params)
{
    if (height < params.nQuidForkHeight) return PowAlgo::RANDOMX;
    return (version & QUID_SHA256D_VERSION_BIT) ? PowAlgo::SHA256D : PowAlgo::RANDOMX;
}

inline const char* PowAlgoName(PowAlgo algo) { return algo == PowAlgo::SHA256D ? "sha256d" : "randomx"; }

#endif // BITCOIN_CONSENSUS_POWALGO_H
