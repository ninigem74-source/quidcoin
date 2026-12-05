// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_QUIDMINER_H
#define BITCOIN_NODE_QUIDMINER_H

#include <script/script.h>

#include <vector>

namespace node {
struct NodeContext;
/** Start the built-in RandomX CPU miner (-mine=<address>, -minethreads=<n>). */
void StartQuidMiner(NodeContext& node, const std::vector<CScript>& payouts, int threads, const std::vector<unsigned char>& anchor = {});
/** Stop it (safe to call if it never started). */
void StopQuidMiner();
} // namespace node

#endif // BITCOIN_NODE_QUIDMINER_H
