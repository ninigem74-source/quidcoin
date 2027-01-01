// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>

#include <consensus/params.h>
#include <consensus/powalgo.h>
#include <tinyformat.h>
#include <util/check.h>

std::string CBlockIndex::ToString() const
{
    return strprintf("CBlockIndex(pprev=%p, nHeight=%d, merkle=%s, hashBlock=%s)",
                     pprev, nHeight, hashMerkleRoot.ToString(), GetBlockHash().ToString());
}

void CChain::SetTip(CBlockIndex& block)
{
    CBlockIndex* pindex = &block;
    vChain.resize(pindex->nHeight + 1);
    while (pindex && vChain[pindex->nHeight] != pindex) {
        vChain[pindex->nHeight] = pindex;
        pindex = pindex->pprev;
    }
}

std::vector<uint256> LocatorEntries(const CBlockIndex* index)
{
    int step = 1;
    std::vector<uint256> have;
    if (index == nullptr) return have;

    have.reserve(32);
    while (index) {
        have.emplace_back(index->GetBlockHash());
        if (index->nHeight == 0) break;
        // Exponentially larger steps back, plus the genesis block.
        int height = std::max(index->nHeight - step, 0);
        // Use skiplist.
        index = index->GetAncestor(height);
        if (have.size() > 10) step *= 2;
    }
    return have;
}

CBlockLocator GetLocator(const CBlockIndex* index)
{
    return CBlockLocator{LocatorEntries(index)};
}

const CBlockIndex* CChain::FindFork(const CBlockIndex& index) const
{
    const auto* pindex{&index};
    if (pindex->nHeight > Height())
        pindex = pindex->GetAncestor(Height());
    while (pindex && !Contains(*pindex))
        pindex = pindex->pprev;
    return pindex;
}

CBlockIndex* CChain::FindEarliestAtLeast(int64_t nTime, int height) const
{
    std::pair<int64_t, int> blockparams = std::make_pair(nTime, height);
    std::vector<CBlockIndex*>::const_iterator lower = std::lower_bound(vChain.begin(), vChain.end(), blockparams,
        [](CBlockIndex* pBlock, const std::pair<int64_t, int>& blockparams) -> bool { return pBlock->GetBlockTimeMax() < blockparams.first || pBlock->nHeight < blockparams.second; });
    return (lower == vChain.end() ? nullptr : *lower);
}

/** Turn the lowest '1' bit in the binary representation of a number into a '0'. */
int static inline InvertLowestOne(int n) { return n & (n - 1); }

/** Compute what height to jump back to with the CBlockIndex::pskip pointer. */
int static inline GetSkipHeight(int height) {
    if (height < 2)
        return 0;

    // Determine which height to jump back to. Any number strictly lower than height is acceptable,
    // but the following expression seems to perform well in simulations (max 110 steps to go back
    // up to 2**18 blocks).
    return (height & 1) ? InvertLowestOne(InvertLowestOne(height - 1)) + 1 : InvertLowestOne(height);
}

const CBlockIndex* CBlockIndex::GetAncestor(int height) const
{
    if (height > nHeight || height < 0) {
        return nullptr;
    }

    const CBlockIndex* pindexWalk = this;
    int heightWalk = nHeight;
    while (heightWalk > height) {
        int heightSkip = GetSkipHeight(heightWalk);
        int heightSkipPrev = GetSkipHeight(heightWalk - 1);
        if (pindexWalk->pskip != nullptr &&
            (heightSkip == height ||
             (heightSkip > height && !(heightSkipPrev < heightSkip - 2 &&
                                       heightSkipPrev >= height)))) {
            // Only follow pskip if pprev->pskip isn't better than pskip->pprev.
            pindexWalk = pindexWalk->pskip;
            heightWalk = heightSkip;
        } else {
            assert(pindexWalk->pprev);
            pindexWalk = pindexWalk->pprev;
            heightWalk--;
        }
    }
    return pindexWalk;
}

CBlockIndex* CBlockIndex::GetAncestor(int height)
{
    return const_cast<CBlockIndex*>(static_cast<const CBlockIndex*>(this)->GetAncestor(height));
}

void CBlockIndex::BuildSkip()
{
    if (pprev)
        pskip = pprev->GetAncestor(GetSkipHeight(nHeight));
}

arith_uint256 GetBitsProof(uint32_t bits)
{
    arith_uint256 bnTarget;
    bool fNegative;
    bool fOverflow;
    bnTarget.SetCompact(bits, &fNegative, &fOverflow);
    if (fNegative || fOverflow || bnTarget == 0)
        return 0;
    // We need to compute 2**256 / (bnTarget+1), but we can't represent 2**256
    // as it's too large for an arith_uint256. However, as 2**256 is at least as large
    // as bnTarget+1, it is equal to ((2**256 - bnTarget - 1) / (bnTarget+1)) + 1,
    // or ~bnTarget / (bnTarget+1) + 1.
    return (~bnTarget / (bnTarget + 1)) + 1;
}

const Consensus::Params* g_quid_work_params{nullptr};

arith_uint256 ArithSqrt(const arith_uint256& n)
{
    // Bit-by-bit integer square root.
    arith_uint256 x{n}, result{0};
    arith_uint256 bit{1};
    bit <<= 254;
    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= result + bit) {
            x -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return result;
}

namespace {
//! How far back to look for the other algorithm's latest block.
constexpr int QUID_WORK_LOOKBACK{10'000};

uint32_t DefaultAlgoBits(PowAlgo algo, const Consensus::Params& params)
{
    return algo == PowAlgo::SHA256D ? params.nShaStartBits : UintToArith256(params.powLimit).GetCompact();
}

//! Longest run of blocks of one mining lane after which the next block of that lane still borrows the other lane's work.
constexpr int MaxRun(PowAlgo algo) { return algo == PowAlgo::SHA256D ? QUID_WORK_MAX_SHA_RUN : QUID_WORK_MAX_RANDOMX_RUN; }

//! Number of blocks of one mining lane in a row ending at `from`, counted up to MaxRun(algo).
int LaneRun(const CBlockIndex* from, PowAlgo algo, const Consensus::Params& params)
{
    int run{0};
    while (from && run < MaxRun(algo) && GetPowAlgo(from->nVersion, from->nHeight, params) == algo) {
        ++run;
        from = from->pprev;
    }
    return run;
}

arith_uint256 GeometricProof(uint32_t own_bits, uint32_t other_bits)
{
    return ArithSqrt(GetBitsProof(own_bits)) * ArithSqrt(GetBitsProof(other_bits));
}

//! nBits of the latest block of `algo` at or before `from` (within the lookback), or the default.
uint32_t LatestAlgoBits(const CBlockIndex* from, PowAlgo algo, const Consensus::Params& params)
{
    for (int steps = 0; from && steps < QUID_WORK_LOOKBACK; ++steps, from = from->pprev) {
        if (algo == PowAlgo::SHA256D && from->nHeight < params.nQuidForkHeight) break; // no SHA-256d before the switch-over
        if (GetPowAlgo(from->nVersion, from->nHeight, params) == algo) return from->nBits;
    }
    return DefaultAlgoBits(algo, params);
}
} // namespace

QuidLaneWork GetQuidLaneWork(const CBlockIndex* tip, const CBlockIndex* fork, const Consensus::Params& params)
{
    QuidLaneWork r;
    for (const CBlockIndex* p = tip; p && p != fork; p = p->pprev) {
        const int lane{int(GetPowAlgo(p->nVersion, p->nHeight, params))};
        r.work[lane] += GetBitsProof(p->nBits);
        ++r.blocks[lane];
    }
    return r;
}

arith_uint256 GetBlockProof(const CBlockIndex& block)
{
    const Consensus::Params* params{g_quid_work_params};
    if (!params || block.nHeight < params->nQuidForkHeight) return GetBitsProof(block.nBits);
    const PowAlgo algo{GetPowAlgo(block.nVersion, block.nHeight, *params)};
    const PowAlgo other{algo == PowAlgo::SHA256D ? PowAlgo::RANDOMX : PowAlgo::SHA256D};
    if (block.nHeight >= params->nQuid9999Height && LaneRun(block.pprev, algo, *params) >= MaxRun(algo)) {
        return GeometricProof(block.nBits, UintToArith256(params->powLimit).GetCompact());
    }
    return GeometricProof(block.nBits, LatestAlgoBits(block.pprev, other, *params));
}

arith_uint256 GetBlockProof(const CBlockHeader& header, const CBlockIndex* prev)
{
    QuidWorkTracker t{prev};
    return t.Add(header);
}

QuidWorkTracker::QuidWorkTracker(const CBlockIndex* start)
{
    const Consensus::Params* params{g_quid_work_params};
    m_height = start ? start->nHeight : -1;
    if (!params || !start) return;
    for (int a = 0; a < 2; ++a) {
        const PowAlgo algo{PowAlgo(a)};
        m_run[a] = LaneRun(start, algo, *params);
        const CBlockIndex* p{start};
        for (int steps = 0; p && steps < QUID_WORK_LOOKBACK; ++steps, p = p->pprev) {
            if (algo == PowAlgo::SHA256D && p->nHeight < params->nQuidForkHeight) break;
            if (GetPowAlgo(p->nVersion, p->nHeight, *params) == algo) {
                m_last_bits[a] = p->nBits;
                m_last_height[a] = p->nHeight;
                break;
            }
        }
    }
}

arith_uint256 QuidWorkTracker::Add(const CBlockHeader& header)
{
    const Consensus::Params* params{g_quid_work_params};
    const int height{++m_height};
    if (!params) return GetBitsProof(header.nBits);
    if (height < params->nQuidForkHeight) {
        // Every block before the switch-over is RandomX: remember it, so a run of headers that
        // crosses the switch-over gets the same work as the block index would give it.
        m_last_bits[int(PowAlgo::RANDOMX)] = header.nBits;
        m_last_height[int(PowAlgo::RANDOMX)] = height;
        m_run[int(PowAlgo::RANDOMX)] = std::min(m_run[int(PowAlgo::RANDOMX)] + 1, MaxRun(PowAlgo::RANDOMX));
        m_run[int(PowAlgo::SHA256D)] = 0;
        return GetBitsProof(header.nBits);
    }
    const PowAlgo algo{GetPowAlgo(header.nVersion, height, *params)};
    const int o{algo == PowAlgo::SHA256D ? 0 : 1};
    // Same lookback rule as LatestAlgoBits: the other algorithm's latest block counts only if it is
    // at most QUID_WORK_LOOKBACK blocks before this one.
    const bool have_other{m_last_height[o] >= 0 && height - m_last_height[o] <= QUID_WORK_LOOKBACK &&
                          !(PowAlgo(o) == PowAlgo::SHA256D && m_last_height[o] < params->nQuidForkHeight)};
    // Same block-9999 rule as GetBlockProof: a long run of one lane borrows no work from the other.
    const bool long_run{height >= params->nQuid9999Height && m_run[int(algo)] >= MaxRun(algo)};
    m_run[int(algo)] = std::min(m_run[int(algo)] + 1, MaxRun(algo));
    m_run[o] = 0;
    const uint32_t other_bits{long_run ? UintToArith256(params->powLimit).GetCompact() :
                              have_other ? m_last_bits[o] : DefaultAlgoBits(PowAlgo(o), *params)};
    m_last_bits[int(algo)] = header.nBits;
    m_last_height[int(algo)] = height;
    return GeometricProof(header.nBits, other_bits);
}

int64_t GetBlockProofEquivalentTime(const CBlockIndex& to, const CBlockIndex& from, const CBlockIndex& tip, const Consensus::Params& params)
{
    arith_uint256 r;
    int sign = 1;
    if (to.nChainWork > from.nChainWork) {
        r = to.nChainWork - from.nChainWork;
    } else {
        r = from.nChainWork - to.nChainWork;
        sign = -1;
    }
    r = r * arith_uint256(params.nPowTargetSpacing) / GetBlockProof(tip);
    if (r.bits() > 63) {
        return sign * std::numeric_limits<int64_t>::max();
    }
    return sign * int64_t(r.GetLow64());
}

/** Find the last common ancestor two blocks have.
 *  Both pa and pb must be non-nullptr. */
const CBlockIndex* LastCommonAncestor(const CBlockIndex* pa, const CBlockIndex* pb) {
    // First rewind to the last common height (the forking point cannot be past one of the two).
    if (pa->nHeight > pb->nHeight) {
        pa = pa->GetAncestor(pb->nHeight);
    } else if (pb->nHeight > pa->nHeight) {
        pb = pb->GetAncestor(pa->nHeight);
    }
    while (pa != pb) {
        // Jump back until pa and pb have a common "skip" ancestor.
        while (pa->pskip != pb->pskip) {
            // This logic relies on the property that equal-height blocks have equal-height skip
            // pointers.
            Assume(pa->nHeight == pb->nHeight);
            Assume(pa->pskip->nHeight == pb->pskip->nHeight);
            pa = pa->pskip;
            pb = pb->pskip;
        }
        // At this point, pa and pb are different, but have equal pskip. The forking point lies in
        // between pa/pb on the one end, and pa->pskip/pb->pskip on the other end.
        pa = pa->pprev;
        pb = pb->pprev;
    }
    return pa;
}
