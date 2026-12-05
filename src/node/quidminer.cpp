// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <node/quidminer.h>

#include <chain.h>
#include <consensus/merkle.h>
#include <interfaces/mining.h>
#include <node/context.h>
#include <node/mining_types.h>
#include <pow.h>
#include <primitives/block.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <sync.h>
#include <util/log.h>
#include <util/strencodings.h>
#include <util/thread.h>
#include <util/time.h>
#include <validation.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <memory>
#include <thread>

namespace node {
namespace {
std::atomic<bool> g_stop{false};
std::thread g_thread;

void MinerLoop(NodeContext& node, std::vector<CScript> payouts, int threads, std::vector<unsigned char> anchor)
{
    ChainstateManager& chainman{*node.chainman};
    const auto& params{chainman.GetConsensus()};
    constexpr uint32_t TRIES_PER_THREAD{500}; // a few seconds per round, then check for a new tip
    LogInfo("Built-in miner: started with %d thread(s), %u payout address(es)", threads, payouts.size());
    uint32_t round{0};
    while (!g_stop) {
        try {
            // Do not mine on an old tip while catching up with peers (would only make orphan blocks).
            const bool syncing{WITH_LOCK(cs_main, return chainman.m_best_header && chainman.m_best_header->nHeight > chainman.ActiveChain().Height())};
            if (syncing) { std::this_thread::sleep_for(std::chrono::seconds{1}); continue; }
            // With several payout addresses, the block at height h pays address number (h-1) mod count:
            // block 1 -> first address, block 2 -> second, ... then round again.
            const int next_height{WITH_LOCK(cs_main, return chainman.ActiveChain().Height()) + 1};
            const CScript& payout{payouts[size_t(next_height - 1) % payouts.size()]};
            std::unique_ptr<interfaces::BlockTemplate> tmpl{node.mining->createNewBlock({.coinbase_output_script = payout}, /*cooldown=*/false)};
            if (!tmpl) { std::this_thread::sleep_for(std::chrono::seconds{1}); continue; }
            CBlock block{tmpl->getBlock()};
            if (!anchor.empty()) {
                // -mineanchor: put the 32-byte hash into a zero-value OP_RETURN output of this block's
                // coinbase, once (only until one block with it is accepted).
                CMutableTransaction cb{*block.vtx[0]};
                cb.vout.emplace_back(0, CScript() << OP_RETURN << anchor);
                block.vtx[0] = MakeTransactionRef(std::move(cb));
            }
            block.hashMerkleRoot = BlockMerkleRoot(block);
            uint256 seed;
            {
                LOCK(cs_main);
                const CBlockIndex* prev{chainman.m_blockman.LookupBlockIndex(block.hashPrevBlock)};
                if (!prev) continue;
                seed = GetRandomXSeedHash(prev);
            }
            const auto started{NodeClock::now()};
            uint64_t total_hashes{0};
            uint32_t nonce{(round++ % 4096) * 1'000'000u}; // spread nonce ranges between rounds
            while (!g_stop) {
                uint64_t done{0};
                if (RandomXMine(block, seed, params, threads, nonce, TRIES_PER_THREAD, g_stop, done)) {
                    auto shared{std::make_shared<const CBlock>(block)};
                    bool new_block{false};
                    if (chainman.ProcessNewBlock(shared, /*force_processing=*/true, /*min_pow_checked=*/true, &new_block) && new_block) {
                        LogInfo("Built-in miner: found block %s", block.GetHash().ToString());
                        if (!anchor.empty()) {
                            LogInfo("Built-in miner: ANCHOR %s is in the coinbase of block %s (height %d)", HexStr(anchor), block.GetHash().ToString(),
                                    WITH_LOCK(cs_main, return chainman.ActiveChain().Height()));
                            anchor.clear();
                        }
                    }
                    break;
                }
                total_hashes += done;
                nonce += TRIES_PER_THREAD * uint32_t(threads);
                const auto secs{std::chrono::duration_cast<std::chrono::seconds>(NodeClock::now() - started).count()};
                // New tip, or the template is a minute old (new transactions, newer time): start again.
                if (WITH_LOCK(cs_main, return chainman.ActiveChain().Tip()->GetBlockHash()) != block.hashPrevBlock) break;
                if (secs >= 60) {
                    LogInfo("Built-in miner: %.1f hashes/second", double(total_hashes) / double(secs));
                    break;
                }
            }
        } catch (const std::exception& e) {
            // Do not give up: e.g. right after a block stamped at the 15-minute future limit,
            // the next block needs a time 1 second later than this node may allow yet.
            LogWarning("Built-in miner: %s (retrying in 2 seconds)", e.what());
            std::this_thread::sleep_for(std::chrono::seconds{2});
        }
    }
    LogInfo("Built-in miner: stopped");
}
} // namespace

void StartQuidMiner(NodeContext& node, const std::vector<CScript>& payouts, int threads, const std::vector<unsigned char>& anchor)
{
    StopQuidMiner();
    g_stop = false;
    g_thread = std::thread(&util::TraceThread, "miner", [&node, payouts, threads, anchor] { MinerLoop(node, payouts, threads, anchor); });
}

void StopQuidMiner()
{
    g_stop = true;
    if (g_thread.joinable()) g_thread.join();
}
} // namespace node
