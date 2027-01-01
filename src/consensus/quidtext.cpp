// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <consensus/quidtext.h>

#include <primitives/transaction.h>
#include <script/script.h>

#include <algorithm>

CAmount QuidBlockSubsidy(int nHeight, const Consensus::Params& consensusParams)
{
    // Quidcoin emission: start at 37,000,000 / 1,750,000 QDC per block, then every
    // nSubsidyHalvingInterval blocks multiply by 2/3 (integer maths, rounding down).
    // Each era releases one third of what is left; the total stays just under 111,000,000 QDC.
    // Slow start (anti-instamine): blocks 0..S-1 pay full * height / S, and the era
    // boundaries move S/2 blocks later, so the coins not paid at the start are paid
    // at the end of the first era instead (the total changes by less than one block reward).
    const CAmount full = 37'000'000 * COIN / 1'750'000;
    const int ss = consensusParams.nSlowStartBlocks;
    if (nHeight < ss) return full * nHeight / ss;
    const int eras = (nHeight - ss / 2) / consensusParams.nSubsidyHalvingInterval;
    CAmount nSubsidy = full;
    for (int i = 0; i < eras && nSubsidy > 0; ++i) {
        nSubsidy = nSubsidy * 2 / 3;
    }
    return nSubsidy;
}

int64_t QuidTextBytes(const CTransaction& tx)
{
    if (tx.IsCoinBase()) return 0;
    int64_t n{0};
    for (const CTxOut& out : tx.vout) {
        if (!out.scriptPubKey.empty() && out.scriptPubKey[0] == OP_RETURN) n += out.scriptPubKey.size();
    }
    return n;
}

int64_t QuidCoinbaseTextBytes(const CTransaction& tx, int height, const Consensus::Params& params)
{
    if (!tx.IsCoinBase() || height < params.nQuid9999Height) return 0;
    int64_t n{0};
    for (const CTxOut& out : tx.vout) {
        if (!out.scriptPubKey.empty() && out.scriptPubKey[0] == OP_RETURN) n += out.scriptPubKey.size();
    }
    return std::max<int64_t>(0, n - QUID_COINBASE_FREE_TEXT_BYTES);
}

CAmount QuidTextFee(int64_t text_bytes, int height, const Consensus::Params& params)
{
    if (height < params.nQuidForkHeight || text_bytes <= 0) return 0;
    if (height >= params.nQuid4444Height) {
        // block-5555 update: same rate, counted in 100-byte steps (a 32-byte stamp pays 1/100 of the 10 KB fee).
        const int64_t steps{(text_bytes + QUID_DATA_FEE_STEP_BYTES - 1) / QUID_DATA_FEE_STEP_BYTES};
        return steps * (QuidBlockSubsidy(height, params) / 3) / (QUID_TEXT_FEE_UNIT_BYTES / QUID_DATA_FEE_STEP_BYTES);
    }
    const int64_t units{(text_bytes + QUID_TEXT_FEE_UNIT_BYTES - 1) / QUID_TEXT_FEE_UNIT_BYTES};
    return units * (QuidBlockSubsidy(height, params) / 3);
}

CAmount QuidTextFeeShare(CAmount block_text_fees, int k)
{
    // block-5555 update: the data fees of block h go to the miners of blocks h+1 .. h+10, one tenth each;
    // the rounding remainder goes to block h+10.
    if (k < 1 || k > QUID_DATA_FEE_SPREAD_BLOCKS) return 0;
    const CAmount share{block_text_fees / QUID_DATA_FEE_SPREAD_BLOCKS};
    return k == QUID_DATA_FEE_SPREAD_BLOCKS ? block_text_fees - share * (QUID_DATA_FEE_SPREAD_BLOCKS - 1) : share;
}

int64_t QuidMinSizeFee(int64_t vsize, int height, const Consensus::Params& params)
{
    if (height < params.nQuid4444Height) return 0;
    return vsize * QUID_MIN_FEE_PER_VBYTE;
}
