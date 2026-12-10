// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NODE_QUIDSTRATUM_H
#define BITCOIN_NODE_QUIDSTRATUM_H

#include <script/script.h>

#include <cstdint>
#include <string>
#include <vector>

namespace node {
struct NodeContext;
/** Start the built-in Stratum server for SHA-256d miners (e.g. Bitaxe), from the block-3000 update on.
 *  payouts: used when a miner's user name is not a Quidcoin address (may be empty). */
bool StartQuidStratum(NodeContext& node, const std::string& bind, uint16_t port, const std::vector<CScript>& payouts, double diff, std::string& error);
void StopQuidStratum();
} // namespace node

#endif // BITCOIN_NODE_QUIDSTRATUM_H
