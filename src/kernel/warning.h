// Copyright (c) 2024-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_KERNEL_WARNING_H
#define BITCOIN_KERNEL_WARNING_H

namespace kernel {
enum class Warning {
    UNKNOWN_NEW_RULES_ACTIVATED,
    LARGE_WORK_INVALID_CHAIN,
    DEEP_REORG_REFUSED,   //!< Quidcoin: a chain switch deeper than -maxreorgdepth was refused
    HASHRATE_ALERT,       //!< Quidcoin: unusual mining seen (sudden speed-up, one payout dominating)
    CANARY_MOVED,         //!< Quidcoin: a canary output (coins nobody can spend) was spent
};
} // namespace kernel
#endif // BITCOIN_KERNEL_WARNING_H
