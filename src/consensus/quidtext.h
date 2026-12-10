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
CAmount QuidTextFee(int64_t text_bytes, int height, const Consensus::Params& params);

#endif // BITCOIN_CONSENSUS_QUIDTEXT_H
