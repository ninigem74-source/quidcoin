// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pow.h>

#include <arith_uint256.h>
#include <chain.h>
#include <primitives/block.h>
#include <uint256.h>
#include <util/check.h>

#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
#include <stdexcept>

#include <consensus/powalgo.h>
#include <hash.h>
#include <randomx.h>
#include <streams.h>

/**
 * Quidcoin difficulty: LWMA (linearly weighted moving average, by Zawy).
 * Looks at the last N = nPowTargetTimespan / nPowTargetSpacing blocks (60), gives
 * newer blocks more weight, and sets the next target so blocks average 5 minutes.
 * Time-warp guards: timestamps are made strictly increasing for the maths, and a
 * single solve time counts as at most 6 target spacings.
 */
/**
 * Quidcoin emergency difficulty (hard fork from nEmergencyDiffHeight): number of halvings for a
 * block at height pindexPrev->nHeight + 1 with time block_time. 0 = normal block. One halving per
 * full nEmergencyDiffGap (2 hours) since the previous block's time. Faking a gap is limited: a
 * block's time must be after the previous block's and at most 15 minutes ahead of real time.
 */
static int EmergencySteps(const CBlockIndex* block_or_prev, int64_t block_time, const Consensus::Params& params, bool is_prev = false)
{
    const CBlockIndex* prev{is_prev ? block_or_prev : block_or_prev->pprev};
    if (!prev || prev->nHeight + 1 < params.nEmergencyDiffHeight) return 0;
    const int64_t gap{block_time - prev->GetBlockTime()};
    if (gap < params.nEmergencyDiffGap) return 0;
    return int(std::min<int64_t>(gap / params.nEmergencyDiffGap, 256));
}

static unsigned int LwmaNextWorkRequired(const CBlockIndex* pindexLast, const Consensus::Params& params)
{
    const int64_t T = params.nPowTargetSpacing;
    const int64_t height = pindexLast->nHeight;
    const arith_uint256 pow_limit = UintToArith256(params.powLimit);

    // Block 1 uses the starting difficulty stored in the genesis block (main: the easiest allowed;
    // the slow-start reward keeps the first blocks' coins tiny). After that the window grows with the chain
    // (1, 2, ... up to N blocks), so difficulty follows real hash power from the start:
    // no cheap "first 60 blocks" for whoever mines first.
    if (height < 1) return pindexLast->nBits; // block 1: the starting difficulty set in the genesis block
    const int64_t N = std::min<int64_t>(params.DifficultyAdjustmentInterval(), height);
    const int64_t k = N * (N + 1) * T / 2;

    arith_uint256 sum_target;
    int64_t sum_weighted_solvetimes = 0;
    int64_t previous_timestamp = pindexLast->GetAncestor(height - N)->GetBlockTime();
    for (int64_t i = height - N + 1, j = 1; i <= height; ++i, ++j) {
        const CBlockIndex* block = pindexLast->GetAncestor(i);
        const int64_t this_timestamp = std::max(block->GetBlockTime(), previous_timestamp + 1);
        const int64_t solvetime = std::min(6 * T, this_timestamp - previous_timestamp);
        previous_timestamp = this_timestamp;
        sum_weighted_solvetimes += solvetime * j;
        arith_uint256 target;
        target.SetCompact(block->nBits);
        // Emergency blocks (see EmergencySteps) count as at most 4 times easier than normal in the
        // average, so one very late block cannot crash the difficulty for the next 60 blocks.
        const int steps{EmergencySteps(block, block->GetBlockTime(), params)};
        if (steps > 2) target >>= (steps - 2);
        sum_target += target / (k * N);
    }
    arith_uint256 next_target = sum_target * sum_weighted_solvetimes;
    if (next_target > pow_limit) next_target = pow_limit;
    return next_target.GetCompact();
}

/**
 * Quidcoin dual mining (from nQuidForkHeight on): each algorithm has its own LWMA difficulty,
 * computed only from its own blocks, aiming at one block per nAlgoTargetSpacing (10 minutes),
 * so both together give about one block per 5 minutes. There is no balancing between them:
 * whichever valid block comes first wins. The emergency rule works per algorithm: 2+ hours
 * after that algorithm's latest block, its difficulty halves (again every further 2 hours).
 */
namespace {
struct AlgoWindow {
    std::vector<const CBlockIndex*> blocks; //!< newest first, same algorithm only
    int64_t base_time{0};                    //!< time before the oldest block used (for its solve time)
    bool have_base{false};
};

//! Latest blocks of `algo` up to and including `from`. For SHA-256d the search stops at the switch-over;
//! the first SHA-256d block's solve time is measured from the block before the switch-over.
AlgoWindow CollectAlgoWindow(const CBlockIndex* from, PowAlgo algo, size_t want, const Consensus::Params& params)
{
    AlgoWindow w;
    const CBlockIndex* p{from};
    // Before the block-9999 update the search stopped after 20,000 blocks: an algorithm that was away longer lost
    // its difficulty. Now it goes back as far as needed.
    const bool limited{from && from->nHeight + 1 < params.nQuid9999Height};
    for (int steps = 0; p && (!limited || steps < 20'000) && w.blocks.size() < want; ++steps, p = p->pprev) {
        if (algo == PowAlgo::SHA256D && p->nHeight < params.nQuidForkHeight) {
            w.base_time = p->GetBlockTime(); // block just before the switch-over
            w.have_base = true;
            return w;
        }
        if (GetPowAlgo(p->nVersion, p->nHeight, params) == algo) w.blocks.push_back(p);
    }
    return w;
}

//! Emergency halvings for a block of this algorithm at time block_time whose previous same-algorithm
//! block (or switch-over base) has time prev_time.
int AlgoEmergencySteps(int64_t block_time, int64_t prev_time, const Consensus::Params& params)
{
    const int64_t gap{block_time - prev_time};
    if (gap < params.nEmergencyDiffGap) return 0;
    return int(std::min<int64_t>(gap / params.nEmergencyDiffGap, 256));
}

unsigned int DualAlgoNextWorkRequired(const CBlockIndex* pindexLast, const CBlockHeader* pblock, const Consensus::Params& params)
{
    const int height{pindexLast->nHeight + 1};
    const PowAlgo algo{pblock ? GetPowAlgo(pblock->nVersion, height, params) : PowAlgo::RANDOMX};
    const arith_uint256 pow_limit{UintToArith256(params.powLimit)};
    const int64_t T{params.nAlgoTargetSpacing};
    const int64_t N_MAX{60};
    // One block more than the window, for the oldest block's solve time.
    AlgoWindow w{CollectAlgoWindow(pindexLast, algo, N_MAX + 1, params)};
    if (w.blocks.empty()) {
        // No block of this algorithm yet: the first SHA-256d block uses the starting difficulty.
        unsigned int bits{algo == PowAlgo::SHA256D ? params.nShaStartBits : pindexLast->nBits};
        if (pblock && w.have_base) {
            const int steps{AlgoEmergencySteps(pblock->GetBlockTime(), w.base_time, params)};
            arith_uint256 t; t.SetCompact(bits);
            if (steps >= 256 || t > (pow_limit >> steps)) return pow_limit.GetCompact();
            t <<= steps;
            bits = t.GetCompact();
        }
        return bits;
    }
    int64_t N;
    int64_t previous_timestamp;
    if (int64_t(w.blocks.size()) > N_MAX) {
        N = N_MAX;
        previous_timestamp = w.blocks[N_MAX]->GetBlockTime();
    } else if (w.have_base) {
        N = w.blocks.size();
        previous_timestamp = w.base_time;
    } else {
        // Short chain (tests only): use what there is.
        N = int64_t(w.blocks.size()) - 1;
        if (N < 1) return w.blocks[0]->nBits;
        previous_timestamp = w.blocks[N]->GetBlockTime();
    }
    // Times of the blocks before each window block (for emergency steps inside the average).
    const int64_t k = N * (N + 1) * T / 2;
    arith_uint256 sum_target;
    int64_t sum_weighted_solvetimes = 0;
    int64_t prev_raw_time{previous_timestamp};
    // Block-9999 update: very late blocks that reached the easiest target (see below).
    const bool clamp_fix{height >= params.nQuid9999Height};
    const uint32_t easiest_bits{pow_limit.GetCompact()};
    std::vector<arith_uint256> clamped;
    for (int64_t j = 1; j <= N; ++j) {
        const CBlockIndex* block{w.blocks[N - j]};
        const int64_t raw_prev_time{prev_raw_time};
        prev_raw_time = block->GetBlockTime();
        const int64_t this_timestamp = std::max(block->GetBlockTime(), previous_timestamp + 1);
        const int64_t solvetime = std::min(6 * T, this_timestamp - previous_timestamp);
        previous_timestamp = this_timestamp;
        sum_weighted_solvetimes += solvetime * j;
        arith_uint256 target;
        target.SetCompact(block->nBits);
        // Emergency blocks count as at most 4 times easier than normal in the average
        // (same as the single-algorithm rule). Blocks before the switch-over keep their old rule.
        int steps{0};
        if (block->nHeight >= params.nQuidForkHeight) {
            steps = AlgoEmergencySteps(block->GetBlockTime(), raw_prev_time, params);
        } else {
            steps = EmergencySteps(block, block->GetBlockTime(), params);
        }
        if (steps > 2) target >>= (steps - 2);
        if (clamp_fix && steps > 2 && block->nBits == easiest_bits) {
            clamped.push_back(target);
            continue;
        }
        sum_target += target / (k * N);
    }
    if (!clamped.empty()) {
        // The easiest target is a floor, so a block that reached it was eased by fewer steps than it waited, and
        // taking all its steps back would count it as much harder than normal (even impossibly hard). It counts
        // as at least as easy as the average of the window's other blocks (the easiest target if there are none).
        const int64_t others{N - int64_t(clamped.size())};
        const arith_uint256 average{others > 0 ? sum_target / others : pow_limit / (k * N)};
        for (const arith_uint256& target : clamped) sum_target += std::max<arith_uint256>(target / (k * N), average);
    }
    arith_uint256 next_target = sum_target * sum_weighted_solvetimes;
    if (next_target > pow_limit) next_target = pow_limit;
    unsigned int normal{next_target.GetCompact()};
    if (!pblock) return normal;
    const int steps{AlgoEmergencySteps(pblock->GetBlockTime(), w.blocks[0]->GetBlockTime(), params)};
    if (steps == 0) return normal;
    arith_uint256 target;
    target.SetCompact(normal);
    if (steps >= 256 || target > (pow_limit >> steps)) return pow_limit.GetCompact();
    target <<= steps;
    return target.GetCompact();
}
} // namespace

unsigned int GetNextWorkRequired(const CBlockIndex* pindexLast, const CBlockHeader *pblock, const Consensus::Params& params)
{
    assert(pindexLast != nullptr);
    unsigned int nProofOfWorkLimit = UintToArith256(params.powLimit).GetCompact();

    // Quidcoin: adjust every block with LWMA (regtest keeps a fixed difficulty).
    if (params.fPowNoRetargeting) {
        // Regtest without -test=lwma: fixed difficulty; the first SHA-256d block uses its starting value.
        if (pblock && pindexLast->nHeight + 1 >= params.nQuidForkHeight &&
            GetPowAlgo(pblock->nVersion, pindexLast->nHeight + 1, params) == PowAlgo::SHA256D) return params.nShaStartBits;
        return pindexLast->nBits;
    }
    if (pindexLast->nHeight + 1 >= params.nQuidForkHeight) return DualAlgoNextWorkRequired(pindexLast, pblock, params);
    const unsigned int normal{LwmaNextWorkRequired(pindexLast, params)};
    // Emergency difficulty: a block 2+ hours after the previous one needs half the work,
    // a quarter after 4+ hours, and so on (never easier than powLimit).
    const int steps{pblock ? EmergencySteps(pindexLast, pblock->GetBlockTime(), params, /*is_prev=*/true) : 0};
    if (steps == 0) return normal;
    const arith_uint256 pow_limit{UintToArith256(params.powLimit)};
    arith_uint256 target;
    target.SetCompact(normal);
    if (steps >= 256 || target > (pow_limit >> steps)) return pow_limit.GetCompact();
    target <<= steps;
    return target.GetCompact();

    // Only change once per difficulty adjustment interval
    if ((pindexLast->nHeight+1) % params.DifficultyAdjustmentInterval() != 0)
    {
        if (params.fPowAllowMinDifficultyBlocks)
        {
            // Special difficulty rule for testnet:
            // If the new block's timestamp is more than 2* 10 minutes
            // then it MUST be a min-difficulty block.
            if (pblock->GetBlockTime() > pindexLast->GetBlockTime() + params.nPowTargetSpacing*2)
                return nProofOfWorkLimit;
            else
            {
                // Return the last non-special-min-difficulty-rules-block
                const CBlockIndex* pindex = pindexLast;
                while (pindex->pprev && pindex->nHeight % params.DifficultyAdjustmentInterval() != 0 && pindex->nBits == nProofOfWorkLimit)
                    pindex = pindex->pprev;
                return pindex->nBits;
            }
        }
        return pindexLast->nBits;
    }

    // Go back by what we want to be 14 days worth of blocks
    int nHeightFirst = pindexLast->nHeight - (params.DifficultyAdjustmentInterval()-1);
    assert(nHeightFirst >= 0);
    const CBlockIndex* pindexFirst = pindexLast->GetAncestor(nHeightFirst);
    assert(pindexFirst);

    return CalculateNextWorkRequired(pindexLast, pindexFirst->GetBlockTime(), params);
}

unsigned int CalculateNextWorkRequired(const CBlockIndex* pindexLast, int64_t nFirstBlockTime, const Consensus::Params& params)
{
    if (params.fPowNoRetargeting)
        return pindexLast->nBits;

    // Limit adjustment step
    int64_t nActualTimespan = pindexLast->GetBlockTime() - nFirstBlockTime;
    if (nActualTimespan < params.nPowTargetTimespan/4)
        nActualTimespan = params.nPowTargetTimespan/4;
    if (nActualTimespan > params.nPowTargetTimespan*4)
        nActualTimespan = params.nPowTargetTimespan*4;

    // Retarget
    const arith_uint256 bnPowLimit = UintToArith256(params.powLimit);
    arith_uint256 bnNew;

    // Special difficulty rule for Testnet4
    if (params.enforce_BIP94) {
        // Here we use the first block of the difficulty period. This way
        // the real difficulty is always preserved in the first block as
        // it is not allowed to use the min-difficulty exception.
        int nHeightFirst = pindexLast->nHeight - (params.DifficultyAdjustmentInterval()-1);
        const CBlockIndex* pindexFirst = pindexLast->GetAncestor(nHeightFirst);
        bnNew.SetCompact(pindexFirst->nBits);
    } else {
        bnNew.SetCompact(pindexLast->nBits);
    }

    bnNew *= nActualTimespan;
    bnNew /= params.nPowTargetTimespan;

    if (bnNew > bnPowLimit)
        bnNew = bnPowLimit;

    return bnNew.GetCompact();
}

// Check that on difficulty adjustments, the new difficulty does not increase
// or decrease beyond the permitted limits.
bool PermittedDifficultyTransition(const Consensus::Params& params, int64_t height, uint32_t old_nbits, uint32_t new_nbits)
{
    if (params.fPowAllowMinDifficultyBlocks) return true;
    // Quidcoin: LWMA may change difficulty at every block, so the Bitcoin
    // 2016-block transition bounds do not apply.
    if (!params.fPowNoRetargeting) return true;

    if (height % params.DifficultyAdjustmentInterval() == 0) {
        int64_t smallest_timespan = params.nPowTargetTimespan/4;
        int64_t largest_timespan = params.nPowTargetTimespan*4;

        const arith_uint256 pow_limit = UintToArith256(params.powLimit);
        arith_uint256 observed_new_target;
        observed_new_target.SetCompact(new_nbits);

        // Calculate the largest difficulty value possible:
        arith_uint256 largest_difficulty_target;
        largest_difficulty_target.SetCompact(old_nbits);
        largest_difficulty_target *= largest_timespan;
        largest_difficulty_target /= params.nPowTargetTimespan;

        if (largest_difficulty_target > pow_limit) {
            largest_difficulty_target = pow_limit;
        }

        // Round and then compare this new calculated value to what is
        // observed.
        arith_uint256 maximum_new_target;
        maximum_new_target.SetCompact(largest_difficulty_target.GetCompact());
        if (maximum_new_target < observed_new_target) return false;

        // Calculate the smallest difficulty value possible:
        arith_uint256 smallest_difficulty_target;
        smallest_difficulty_target.SetCompact(old_nbits);
        smallest_difficulty_target *= smallest_timespan;
        smallest_difficulty_target /= params.nPowTargetTimespan;

        if (smallest_difficulty_target > pow_limit) {
            smallest_difficulty_target = pow_limit;
        }

        // Round and then compare this new calculated value to what is
        // observed.
        arith_uint256 minimum_new_target;
        minimum_new_target.SetCompact(smallest_difficulty_target.GetCompact());
        if (minimum_new_target > observed_new_target) return false;
    } else if (old_nbits != new_nbits) {
        return false;
    }
    return true;
}

// Bypasses the actual proof of work check during fuzz testing with a simplified validation checking whether
// the most significant bit of the last byte of the hash is set.
bool CheckProofOfWork(uint256 hash, unsigned int nBits, const Consensus::Params& params)
{
    if (EnableFuzzDeterminism()) return (hash.data()[31] & 0x80) == 0;
    return CheckProofOfWorkImpl(hash, nBits, params);
}

std::optional<arith_uint256> DeriveTarget(unsigned int nBits, const uint256 pow_limit)
{
    bool fNegative;
    bool fOverflow;
    arith_uint256 bnTarget;

    bnTarget.SetCompact(nBits, &fNegative, &fOverflow);

    // Check range
    if (fNegative || bnTarget == 0 || fOverflow || bnTarget > UintToArith256(pow_limit))
        return {};

    return bnTarget;
}

bool CheckProofOfWorkImpl(uint256 hash, unsigned int nBits, const Consensus::Params& params)
{
    auto bnTarget{DeriveTarget(nBits, params.powLimit)};
    if (!bnTarget) return false;

    // Check proof of work matches claimed amount
    if (UintToArith256(hash) > bnTarget)
        return false;

    return true;
}

bool CheckProofOfWorkTarget(unsigned int nBits, const Consensus::Params& params)
{
    if (EnableFuzzDeterminism()) return true;
    return DeriveTarget(nBits, params.powLimit).has_value();
}

int64_t GetRandomXSeedHeight(int64_t height)
{
    if (height <= RANDOMX_SEED_EPOCH + RANDOMX_SEED_LAG) return 0;
    return (height - RANDOMX_SEED_LAG - 1) & ~int64_t{RANDOMX_SEED_EPOCH - 1};
}

uint256 GetRandomXSeedHash(const CBlockIndex* pindexPrev)
{
    assert(pindexPrev != nullptr);
    const CBlockIndex* seed_block = pindexPrev->GetAncestor(GetRandomXSeedHeight(pindexPrev->nHeight + 1));
    assert(seed_block != nullptr);
    return seed_block->GetBlockHash();
}

namespace {
//! Up to three RandomX caches (256 MiB each, allocated only when needed): the current
//! seed, the previous one, and one spare, so blocks near a seed change or a short
//! reorg across one do not force the 256 MiB cache to be rebuilt again and again.
//! When all three are in use, the least recently used one is replaced.
struct RandomXSlot {
    uint256 seed;
    uint64_t last_used{0};
    randomx_flags flags{RANDOMX_FLAG_DEFAULT};
    randomx_cache* cache{nullptr};
    randomx_vm* vm{nullptr};
};
std::mutex g_randomx_mutex;
RandomXSlot g_randomx_slots[3];
uint64_t g_randomx_use_counter{0};

void InitRandomXSlot(RandomXSlot& slot, const uint256& seed)
{
    if (!slot.cache) {
        // Use the fastest mode this CPU offers (JIT, AES); fall back to the portable interpreter.
        slot.flags = randomx_get_flags();
        slot.cache = randomx_alloc_cache(slot.flags);
        if (!slot.cache) {
            slot.flags = RANDOMX_FLAG_DEFAULT;
            slot.cache = randomx_alloc_cache(slot.flags);
        }
        if (!slot.cache) throw std::runtime_error("RandomX: cannot allocate cache (needs 256 MiB of memory)");
    }
    randomx_init_cache(slot.cache, seed.data(), seed.size());
    if (slot.vm) {
        randomx_vm_set_cache(slot.vm, slot.cache);
    } else {
        slot.vm = randomx_create_vm(slot.flags, slot.cache, nullptr);
        if (!slot.vm) throw std::runtime_error("RandomX: cannot create virtual machine");
    }
    slot.seed = seed;
}
} // namespace

uint256 GetRandomXPowHash(const CBlockHeader& header, const uint256& seed)
{
    DataStream ss{};
    ss << header;
    uint256 result;
    std::lock_guard<std::mutex> lock(g_randomx_mutex);
    RandomXSlot* slot{nullptr};
    for (auto& s : g_randomx_slots) {
        if (s.vm && s.seed == seed) slot = &s;
    }
    if (!slot) {
        slot = &g_randomx_slots[0];
        for (auto& s : g_randomx_slots) {
            if (s.last_used < slot->last_used) slot = &s; // unused slots have last_used 0
        }
        InitRandomXSlot(*slot, seed);
    }
    slot->last_used = ++g_randomx_use_counter;
    randomx_calculate_hash(slot->vm, ss.data(), ss.size(), result.data());
    return result;
}

bool CheckRandomXProofOfWork(const CBlockHeader& header, const CBlockIndex* pindexPrev, const Consensus::Params& params)
{
    if (EnableFuzzDeterminism()) return true;
    // Quidcoin dual mining: a SHA-256d block's proof of work is its ordinary block hash (double SHA-256).
    if (GetPowAlgo(header.nVersion, pindexPrev->nHeight + 1, params) == PowAlgo::SHA256D) {
        return CheckProofOfWorkImpl(header.GetHash(), header.nBits, params);
    }
    return CheckProofOfWorkImpl(GetRandomXPowHash(header, GetRandomXSeedHash(pindexPrev)), header.nBits, params);
}

QuidHeaderPowChecker::QuidHeaderPowChecker(const CBlockIndex& start, const arith_uint256& needed_work, const Consensus::Params& params)
    : m_start{start}, m_params{params}, m_height{start.nHeight}, m_needed{needed_work.getdouble()},
      m_hardest{UintToArith256(params.powLimit)}
{
}

bool QuidHeaderPowChecker::Check(const CBlockHeader& header, const arith_uint256& work)
{
    const int64_t height{++m_height};
    const uint256 hash{header.GetHash()};
    if (height % RANDOMX_SEED_EPOCH == 0) m_seeds[height] = hash;
    if (EnableFuzzDeterminism()) return true;
    const auto target{DeriveTarget(header.nBits, m_params.powLimit)};
    if (!target) return false;
    if (GetPowAlgo(header.nVersion, height, m_params) == PowAlgo::SHA256D) return UintToArith256(hash) <= *target;

    const bool harder{*target < (m_hardest >> 1)};
    if (!harder && m_needed > 0 && m_rng.rand64() * 0x1p-64 * m_needed >= work.getdouble() * QUID_POW_SAMPLES) return true;
    const int64_t seed_height{GetRandomXSeedHeight(height)};
    uint256 seed;
    if (seed_height <= m_start.nHeight) {
        seed = m_start.GetAncestor(seed_height)->GetBlockHash();
    } else {
        seed = m_seeds.at(seed_height);
        m_seeds.erase(m_seeds.begin(), m_seeds.find(seed_height)); // older ones are not needed again
    }
    if (!CheckProofOfWorkImpl(GetRandomXPowHash(header, seed), header.nBits, m_params)) return false;
    if (*target < m_hardest) m_hardest = *target;
    return true;
}

bool QuidCheckHeadersClaim(const CBlockIndex& start, std::span<const CBlockHeader> headers, const arith_uint256& needed_work, const Consensus::Params& params)
{
    // Temporary chain on top of `start`, only for the difficulty rule. All cheap checks come first.
    std::deque<CBlockIndex> chain; // the entries point to each other: they must not move
    const CBlockIndex* prev{&start};
    for (const CBlockHeader& h : headers) {
        if (h.nBits != GetNextWorkRequired(prev, &h, params)) return false;
        CBlockIndex& index{chain.emplace_back(h)};
        index.nHeight = prev->nHeight + 1;
        index.pprev = const_cast<CBlockIndex*>(prev);
        index.BuildSkip();
        prev = &index;
    }
    QuidHeaderPowChecker checker{start, needed_work, params};
    QuidWorkTracker tracker{&start};
    return std::ranges::all_of(headers, [&](const CBlockHeader& h) { return checker.Check(h, tracker.Add(h)); });
}

namespace {
//! Mining state: one 2 GiB dataset shared by all mining threads, one VM per thread.
std::mutex g_randomx_fast_mutex;
uint256 g_fast_seed;
bool g_fast_ready{false};
randomx_flags g_fast_flags{RANDOMX_FLAG_DEFAULT};
randomx_cache* g_fast_cache{nullptr};
randomx_dataset* g_fast_dataset{nullptr};
std::vector<randomx_vm*> g_fast_vms;

//! Build (or rebuild for a new seed) the dataset and at least `vms` VMs. Needs g_randomx_fast_mutex.
bool EnsureFastDataset(const uint256& seed, size_t vms)
{
    if (!g_fast_cache) {
        g_fast_flags = randomx_get_flags();
        g_fast_cache = randomx_alloc_cache(g_fast_flags);
        if (!g_fast_cache) { g_fast_flags = RANDOMX_FLAG_DEFAULT; g_fast_cache = randomx_alloc_cache(g_fast_flags); }
        if (!g_fast_cache) return false;
    }
    // Checked on its own: if this failed before (not enough memory), the cache above already exists.
    if (!g_fast_dataset) {
        g_fast_dataset = randomx_alloc_dataset(RANDOMX_FLAG_DEFAULT);
        if (!g_fast_dataset) return false;
    }
    if (!g_fast_ready || g_fast_seed != seed) {
        randomx_init_cache(g_fast_cache, seed.data(), seed.size());
        const uint64_t items{randomx_dataset_item_count()}; // 64-bit: unsigned long has 32 bits on Windows
        const unsigned threads{std::max(1u, std::thread::hardware_concurrency())};
        std::vector<std::thread> workers;
        for (unsigned t = 0; t < threads; ++t) {
            const auto start{static_cast<unsigned long>(items * t / threads)}, end{static_cast<unsigned long>(items * (t + 1) / threads)};
            workers.emplace_back([start, end] { randomx_init_dataset(g_fast_dataset, g_fast_cache, start, end - start); });
        }
        for (auto& w : workers) w.join();
        for (auto* vm : g_fast_vms) randomx_vm_set_dataset(vm, g_fast_dataset);
        g_fast_seed = seed;
        g_fast_ready = true;
    }
    while (g_fast_vms.size() < vms) {
        randomx_vm* vm = randomx_create_vm(g_fast_flags | RANDOMX_FLAG_FULL_MEM, nullptr, g_fast_dataset);
        if (!vm) vm = randomx_create_vm(RANDOMX_FLAG_FULL_MEM, nullptr, g_fast_dataset);
        if (!vm) return false;
        g_fast_vms.push_back(vm);
    }
    return true;
}

uint256 HashWithVm(randomx_vm* vm, const CBlockHeader& header)
{
    DataStream ss{};
    ss << header;
    uint256 result;
    randomx_calculate_hash(vm, ss.data(), ss.size(), result.data());
    return result;
}
} // namespace

uint256 GetRandomXPowHashFast(const CBlockHeader& header, const uint256& seed)
{
    std::lock_guard<std::mutex> lock(g_randomx_fast_mutex);
    if (!EnsureFastDataset(seed, 1)) return GetRandomXPowHash(header, seed); // not enough memory: light mode
    return HashWithVm(g_fast_vms[0], header);
}

bool RandomXMine(CBlockHeader& header, const uint256& seed, const Consensus::Params& params, int threads,
                 uint32_t nonce_start, uint32_t tries_per_thread, const std::atomic<bool>& stop, uint64_t& hashes_done)
{
    const auto target{DeriveTarget(header.nBits, params.powLimit)};
    if (!target) return false;
    threads = std::max(1, threads);
    std::lock_guard<std::mutex> lock(g_randomx_fast_mutex);
    if (!EnsureFastDataset(seed, threads)) throw std::runtime_error("RandomX: not enough memory to mine (needs about 2.1 GiB plus 2 MiB per thread)");
    std::atomic<bool> found{false};
    std::atomic<uint64_t> hashes{0};
    uint32_t found_nonce{0};
    std::mutex found_mutex;
    std::vector<std::thread> workers;
    for (int t = 0; t < threads; ++t) {
        workers.emplace_back([&, t] {
            CBlockHeader h{header};
            for (uint32_t i = 0; i < tries_per_thread && !found && !stop; ++i) {
                h.nNonce = nonce_start + uint32_t(t) + i * uint32_t(threads);
                ++hashes;
                if (UintToArith256(HashWithVm(g_fast_vms[t], h)) <= *target) {
                    std::lock_guard<std::mutex> l(found_mutex);
                    if (!found) { found = true; found_nonce = h.nNonce; }
                }
            }
        });
    }
    for (auto& w : workers) w.join();
    hashes_done = hashes;
    if (found) header.nNonce = found_nonce;
    return found;
}
