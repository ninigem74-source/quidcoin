// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <arith_uint256.h>
#include <chain.h>
#include <chainparams.h>
#include <consensus/powalgo.h>
#include <pow.h>
#include <test/util/setup_common.h>
#include <validation.h>

#include <deque>
#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_AUTO_TEST_SUITE(quidcoin_node_fixes_tests)

BOOST_FIXTURE_TEST_CASE(work_tracker_across_switch_over, TestingSetup)
{
    // Headers that cross the block-3000 switch-over must get the same work as block index entries.
    const auto& params{Params().GetConsensus()};
    const int fork{params.nQuidForkHeight};
    std::deque<CBlockIndex> chain;
    std::vector<CBlockHeader> headers;
    for (int h = fork - 5; h < fork + 5; ++h) {
        CBlockHeader header;
        header.nBits = h % 2 ? 0x1f00ffff : 0x1e00ffff;
        header.nVersion = 0x20000000 | (h >= fork && h % 3 == 0 ? QUID_SHA256D_VERSION_BIT : 0);
        headers.push_back(header);
        CBlockIndex& index{chain.emplace_back(header)};
        index.nHeight = h;
        if (chain.size() > 1) index.pprev = &chain[chain.size() - 2];
    }
    arith_uint256 expected;
    for (size_t i = 1; i < chain.size(); ++i) expected += GetBlockProof(chain[i]);
    BOOST_CHECK(CalculateClaimedHeadersWork(&chain[0], std::span{headers}.subspan(1)) == expected);
}

BOOST_FIXTURE_TEST_CASE(header_claims_need_proof_of_work, RegTestingSetup)
{
    const auto& params{Params().GetConsensus()};
    const CBlockIndex& start{*WITH_LOCK(cs_main, return m_node.chainman->ActiveTip())};
    std::vector<CBlockHeader> headers;
    CBlockHeader h{start.GetBlockHeader()};
    for (int i = 0; i < 100; ++i) {
        h.hashPrevBlock = h.GetHash();
        ++h.nTime;
        h.nNonce = 0;
        while (!CheckProofOfWorkImpl(GetRandomXPowHash(h, start.GetBlockHash()), h.nBits, params)) ++h.nNonce;
        headers.push_back(h);
    }
    const arith_uint256 work{CalculateClaimedHeadersWork(&start, headers)};
    BOOST_CHECK(QuidCheckHeadersClaim(start, headers, work, params));
    // More real work than needed is fine too.
    BOOST_CHECK(QuidCheckHeadersClaim(start, headers, work / 10, params));

    // Wrong difficulty.
    auto bad{headers};
    bad.back().nBits = 0x03000001;
    BOOST_CHECK(!QuidCheckHeadersClaim(start, bad, work, params));

    // Right difficulty, but the second half has no proof of work (chance to pass: below 1 in a million).
    bad = headers;
    for (size_t i = 50; i < bad.size(); ++i) {
        bad[i].hashPrevBlock = bad[i - 1].GetHash();
        while (CheckProofOfWorkImpl(GetRandomXPowHash(bad[i], start.GetBlockHash()), bad[i].nBits, params)) ++bad[i].nNonce;
    }
    BOOST_CHECK(!QuidCheckHeadersClaim(start, bad, work, params));
}

namespace {
/** Block index entries only (no real blocks), on main network rules. */
struct FakeChain {
    const Consensus::Params& params{Params().GetConsensus()};
    std::deque<CBlockIndex> blocks;
    std::deque<uint256> hashes;
    CBlockHeader Header(int64_t time, bool sha) const
    {
        CBlockHeader h;
        h.nVersion = 0x20000000 | (sha ? QUID_SHA256D_VERSION_BIT : 0);
        h.nTime = time;
        return h;
    }
    uint32_t Next(int64_t time, bool sha) const
    {
        const CBlockHeader h{Header(time, sha)};
        return GetNextWorkRequired(&blocks.back(), &h, params);
    }
    void Add(int height, int64_t time, bool sha, uint32_t bits)
    {
        CBlockHeader h{Header(time, sha)};
        h.nBits = bits;
        const CBlockIndex* prev{blocks.empty() ? nullptr : &blocks.back()};
        CBlockIndex& index{blocks.emplace_back(h)};
        index.nHeight = height;
        index.pprev = const_cast<CBlockIndex*>(prev);
        index.phashBlock = &hashes.emplace_back(h.GetHash());
    }
    int Height() const { return blocks.back().nHeight; }
    int64_t Time() const { return blocks.back().GetBlockTime(); }
};
constexpr uint32_t RX_BITS{0x1f00ffff}, SHA_BITS{0x1a7fffff};
} // namespace

BOOST_FIXTURE_TEST_CASE(long_run_work_from_9999, TestingSetup)
{
    for (const bool sha_runs : {true, false}) {
        // Runs of 8 blocks of one kind with one block of the other kind between them, crossing the update height.
        const int max_run{sha_runs ? QUID_WORK_MAX_SHA_RUN : QUID_WORK_MAX_RANDOMX_RUN};
        FakeChain c;
        const int fork{c.params.nQuid9999Height};
        c.Add(fork - 18, 1'800'000'000, !sha_runs, sha_runs ? RX_BITS : SHA_BITS);
        std::vector<CBlockHeader> headers;
        for (int i = 1; i < 54; ++i) {
            const bool sha{(i % 9 != 0) == sha_runs};
            c.Add(fork - 18 + i, c.Time() + 300, sha, sha ? SHA_BITS : RX_BITS);
            headers.push_back(c.blocks.back().GetBlockHeader());
        }
        arith_uint256 total;
        const arith_uint256 full{ArithSqrt(GetBitsProof(SHA_BITS)) * ArithSqrt(GetBitsProof(RX_BITS))};
        const arith_uint256 alone{ArithSqrt(GetBitsProof(sha_runs ? SHA_BITS : RX_BITS)) * ArithSqrt(GetBitsProof(UintToArith256(c.params.powLimit).GetCompact()))};
        for (int i = 1; i < 54; ++i) {
            const arith_uint256 proof{GetBlockProof(c.blocks[i])};
            total += proof;
            const bool long_run{c.blocks[i].nHeight >= fork && i % 9 > max_run};
            BOOST_CHECK(proof == (long_run ? alone : full));
            // A tracker started at any block gives the same work.
            BOOST_CHECK(GetBlockProof(headers[i - 1], &c.blocks[i - 1]) == proof);
        }
        BOOST_CHECK(CalculateClaimedHeadersWork(&c.blocks[0], headers) == total);
    }
}

BOOST_FIXTURE_TEST_CASE(very_late_block_difficulty_from_9999, TestingSetup)
{
    // One SHA-256d block comes 96 h or 2,000 h late, at the easiest target. The next one must not be harder than
    // normal, for windows with many and with few other blocks. The old rule stays below the update height.
    for (const bool after : {false, true}) {
        for (const int hours : {96, 2000}) {
            FakeChain c;
            int h{after ? c.params.nQuid9999Height : c.params.nQuidForkHeight + 200};
            c.Add(h++, 1'800'000'000, false, RX_BITS);
            for (int i = 0; i < 130; ++i) c.Add(h++, c.Time() + 300, i % 2, i % 2 ? SHA_BITS : RX_BITS);
            const arith_uint256 normal{GetBitsProof(SHA_BITS)};
            for (int late = 0; late < 70; ++late) {
                const int64_t t{c.Time() + hours * 3600};
                const uint32_t bits{c.Next(t, true)};
                BOOST_CHECK(bits == UintToArith256(c.params.powLimit).GetCompact());
                c.Add(h++, t, true, bits);
                const uint32_t next{c.Next(t + 600, true)};
                BOOST_REQUIRE(!after || next != 0);
                if (after) BOOST_CHECK(GetBitsProof(next) <= normal);
            }
        }
    }
}

BOOST_FIXTURE_TEST_CASE(old_lane_difficulty_kept_from_9999, TestingSetup)
{
    // RandomX comes back after 20,100 SHA-256d blocks: it gets its own (eased) difficulty, never SHA's.
    FakeChain c;
    int h{c.params.nQuid9999Height};
    c.Add(h++, 1'800'000'000, false, RX_BITS);
    for (int i = 0; i < 70; ++i) c.Add(h++, c.Time() + 300, false, RX_BITS);
    for (int i = 0; i < 20'100; ++i) c.Add(h++, c.Time() + 600, true, SHA_BITS);
    BOOST_CHECK(c.Next(c.Time() + 600, false) == UintToArith256(c.params.powLimit).GetCompact());
}

BOOST_AUTO_TEST_SUITE_END()
