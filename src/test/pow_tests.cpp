// Copyright (c) 2015-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <chain.h>
#include <chainparams.h>
#include <pow.h>
#include <test/util/random.h>
#include <test/util/common.h>
#include <test/util/setup_common.h>
#include <util/chaintype.h>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(pow_tests, BasicTestingSetup)

// Bitcoin's 2016-block tests (get_next_work*) are gone: Quidcoin sets the difficulty at every block.
// More difficulty tests: quidcoin_node_fixes_tests.cpp and test/functional (dual_lwma_test, fork9999_test).

/* Steady 5-minute blocks keep the difficulty, fast blocks raise it, slow blocks lower it, and it never gets easier than the limit */
BOOST_AUTO_TEST_CASE(lwma_every_block)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    const auto& consensus = chainParams->GetConsensus();
    const auto next_target = [&](int64_t spacing, uint32_t bits) {
        std::vector<CBlockIndex> blocks(1000); // one mining kind only (before block 3000)
        for (size_t i = 0; i < blocks.size(); ++i) {
            blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
            blocks[i].nHeight = i;
            blocks[i].nTime = 1'800'000'000 + i * spacing;
            blocks[i].nBits = bits;
            blocks[i].BuildSkip();
        }
        CBlockHeader next;
        next.nTime = blocks.back().nTime + spacing;
        const unsigned int next_bits{GetNextWorkRequired(&blocks.back(), &next, consensus)};
        BOOST_CHECK(PermittedDifficultyTransition(consensus, 1000, bits, next_bits));
        arith_uint256 target;
        target.SetCompact(next_bits);
        return target;
    };
    constexpr uint32_t BITS{0x1e00ffff};
    arith_uint256 old_target;
    old_target.SetCompact(BITS);
    const arith_uint256 limit{UintToArith256(consensus.powLimit)};

    const arith_uint256 steady{next_target(consensus.nPowTargetSpacing, BITS)};
    BOOST_CHECK(steady > old_target / 100 * 98);
    BOOST_CHECK(steady < old_target / 100 * 102);
    BOOST_CHECK(next_target(consensus.nPowTargetSpacing / 2, BITS) < old_target / 100 * 60);
    BOOST_CHECK(next_target(consensus.nPowTargetSpacing * 2, BITS) > old_target / 100 * 150);
    BOOST_CHECK(next_target(consensus.nPowTargetSpacing * 6, limit.GetCompact()) <= limit);
}

/* The main network's settings: changing one of these by accident would split the chain */
BOOST_AUTO_TEST_CASE(quidcoin_main_settings)
{
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    const auto& consensus = chainParams->GetConsensus();
    BOOST_CHECK_EQUAL(consensus.hashGenesisBlock.ToString(), "d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7");
    BOOST_CHECK_EQUAL(consensus.nPowTargetSpacing, 300);
    BOOST_CHECK_EQUAL(consensus.nPowTargetTimespan, 60 * 300);
    BOOST_CHECK_EQUAL(consensus.nSubsidyHalvingInterval, 1'750'000);
    BOOST_CHECK_EQUAL(consensus.nSlowStartBlocks, 1'000);
    BOOST_CHECK_EQUAL(consensus.nEmergencyDiffHeight, 1'400);
    BOOST_CHECK_EQUAL(consensus.nQuidForkHeight, 3'000);
    BOOST_CHECK_EQUAL(consensus.nQuid4444Height, 5'555);
    BOOST_CHECK_EQUAL(consensus.nQuid9999Height, 9'999);
    BOOST_CHECK_EQUAL(chainParams->GetDefaultPort(), 27333);
    BOOST_CHECK_EQUAL(chainParams->Bech32HRP(), "qd");
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_negative_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    nBits = UintToArith256(consensus.powLimit).GetCompact(true);
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_overflow_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits{~0x00800000U};
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_too_easy_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 nBits_arith = UintToArith256(consensus.powLimit);
    nBits_arith *= 2;
    nBits = nBits_arith.GetCompact();
    hash = uint256{1};
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_biger_hash_than_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith = UintToArith256(consensus.powLimit);
    nBits = hash_arith.GetCompact();
    hash_arith *= 2; // hash > nBits
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(CheckProofOfWork_test_zero_target)
{
    const auto consensus = CreateChainParams(*m_node.args, ChainType::MAIN)->GetConsensus();
    uint256 hash;
    unsigned int nBits;
    arith_uint256 hash_arith{0};
    nBits = hash_arith.GetCompact();
    hash = ArithToUint256(hash_arith);
    BOOST_CHECK(!CheckProofOfWork(hash, nBits, consensus));
}

BOOST_AUTO_TEST_CASE(GetBlockProofEquivalentTime_test)
{
    // One kind of mining only: forget the two-lane settings left by tests that ran before this one.
    g_quid_work_params = nullptr;
    const auto chainParams = CreateChainParams(*m_node.args, ChainType::MAIN);
    std::vector<CBlockIndex> blocks(10000);
    for (int i = 0; i < 10000; i++) {
        blocks[i].pprev = i ? &blocks[i - 1] : nullptr;
        blocks[i].nHeight = i;
        blocks[i].nTime = 1269211443 + i * chainParams->GetConsensus().nPowTargetSpacing;
        blocks[i].nBits = 0x207fffff; /* target 0x7fffff000... */
        blocks[i].nChainWork = i ? blocks[i - 1].nChainWork + GetBlockProof(blocks[i - 1]) : arith_uint256(0);
    }

    for (int j = 0; j < 1000; j++) {
        CBlockIndex *p1 = &blocks[m_rng.randrange(10000)];
        CBlockIndex *p2 = &blocks[m_rng.randrange(10000)];
        CBlockIndex *p3 = &blocks[m_rng.randrange(10000)];

        int64_t tdiff = GetBlockProofEquivalentTime(*p1, *p2, *p3, chainParams->GetConsensus());
        BOOST_CHECK_EQUAL(tdiff, p1->GetBlockTime() - p2->GetBlockTime());
    }
}

void sanity_check_chainparams(const ArgsManager& args, ChainType chain_type)
{
    const auto chainParams = CreateChainParams(args, chain_type);
    const auto consensus = chainParams->GetConsensus();

    // hash genesis is correct
    BOOST_CHECK_EQUAL(consensus.hashGenesisBlock, chainParams->GenesisBlock().GetHash());

    // target timespan is an even multiple of spacing
    BOOST_CHECK_EQUAL(consensus.nPowTargetTimespan % consensus.nPowTargetSpacing, 0);

    // genesis nBits is positive, doesn't overflow and is lower than powLimit
    arith_uint256 pow_compact;
    bool neg, over;
    pow_compact.SetCompact(chainParams->GenesisBlock().nBits, &neg, &over);
    BOOST_CHECK(!neg);
    BOOST_CHECK(pow_compact != 0);
    BOOST_CHECK(!over);
    BOOST_CHECK(UintToArith256(consensus.powLimit) >= pow_compact);

    // The difficulty sum times its largest weighted time must fit in 256 bits -- see pow.cpp:LwmaNextWorkRequired().
    // The sum is divided by k * N first (N = 60 blocks, k = N * (N + 1) / 2 * spacing) and one block counts at most 6 spacings.
    if (chain_type == ChainType::MAIN) {
        const int64_t n{consensus.nPowTargetTimespan / consensus.nPowTargetSpacing};
        const int64_t k{n * (n + 1) / 2 * consensus.nPowTargetSpacing};
        const arith_uint256 largest_sum{UintToArith256(consensus.powLimit) / (k * n) * n};
        const arith_uint256 max{UintToArith256(uint256{"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"})};
        BOOST_CHECK(largest_sum < max / (6 * k));
    }
}

BOOST_AUTO_TEST_CASE(ChainParams_MAIN_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::MAIN);
}

BOOST_AUTO_TEST_CASE(ChainParams_REGTEST_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::REGTEST);
}

BOOST_AUTO_TEST_CASE(ChainParams_TESTNET_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::TESTNET);
}

BOOST_AUTO_TEST_CASE(ChainParams_TESTNET4_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::TESTNET4);
}

BOOST_AUTO_TEST_CASE(ChainParams_SIGNET_sanity)
{
    sanity_check_chainparams(*m_node.args, ChainType::SIGNET);
}

BOOST_AUTO_TEST_SUITE_END()
