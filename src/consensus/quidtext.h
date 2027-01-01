// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CONSENSUS_QUIDTEXT_H
#define BITCOIN_CONSENSUS_QUIDTEXT_H

#include <consensus/amount.h>
#include <consensus/params.h>

#include <cstdint>

class CTransaction;
class CScript;

/** Quidcoin block reward (emission schedule); GetBlockSubsidy() returns this. */
CAmount QuidBlockSubsidy(int height, const Consensus::Params& params);

/** Quidcoin block-3000 update: text (OP_RETURN data) rules.
 *  Text = all OP_RETURN outputs of a (non-coinbase) transaction, counted as their full script size.
 *  Fee: 1/3 of the block reward for each started 10,000 bytes, paid by the transaction and passed on to the
 *  miner of the NEXT block (the block that includes it may not keep it). At most 1,000,000 bytes of text per
 *  transaction and per block. */
static constexpr int64_t QUID_TEXT_MAX_BYTES{1'000'000};
static constexpr int64_t QUID_TEXT_FEE_UNIT_BYTES{10'000};
int64_t QuidTextBytes(const CTransaction& tx);
/** block-9999 update: OP_RETURN data in the block reward transaction counts in the per-block limit too, except its
 *  first QUID_COINBASE_FREE_TEXT_BYTES bytes (room for the witness commitment and a fingerprint). It pays no fee.
 *  Returns the bytes that count; 0 before the update and for other transactions. */
static constexpr int64_t QUID_COINBASE_FREE_TEXT_BYTES{1'000};
int64_t QuidCoinbaseTextBytes(const CTransaction& tx, int height, const Consensus::Params& params);
/** block-5555 update (from Consensus::Params::nQuid4444Height):
 *  - data (text, timestamps, fingerprints, node announcements) pays the same rate in 100-byte steps;
 *  - the data fees of a block are shared out over the NEXT 10 blocks' miners (the includer gets none);
 *  - every non-coinbase transaction pays at least QUID_MIN_FEE_PER_VBYTE per virtual byte (more space pays more). */
static constexpr int64_t QUID_DATA_FEE_STEP_BYTES{100};
static constexpr int QUID_DATA_FEE_SPREAD_BLOCKS{10};
static constexpr int64_t QUID_MIN_FEE_PER_VBYTE{1};
/** Share of a block's data fees that the k-th block after it (k = 1..10) may claim. */
CAmount QuidTextFeeShare(CAmount block_text_fees, int k);
/** Consensus minimum fee for a transaction of this virtual size (0 before the block-5555 update). */
int64_t QuidMinSizeFee(int64_t vsize, int height, const Consensus::Params& params);
CAmount QuidTextFee(int64_t text_bytes, int height, const Consensus::Params& params);

#endif // BITCOIN_CONSENSUS_QUIDTEXT_H
