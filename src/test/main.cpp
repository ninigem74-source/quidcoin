// Copyright (c) 2011-present The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

/**
 * See https://www.boost.org/doc/libs/1_78_0/libs/test/doc/html/boost_test/adv_scenarios/single_header_customizations/multiple_translation_units.html
 */
// Boost.Test's SIGSTKSZ alternate stack can be smaller than Linux requires on musl.
#define BOOST_TEST_DISABLE_ALT_STACK
#define BOOST_TEST_MODULE Bitcoin Core Test Suite

#include <boost/test/included/unit_test.hpp>

#include <test/util/setup_common.h>

#include <cstdlib>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

/**
 * Retrieve the command line arguments from boost.
 * Allows usage like:
 * `test_bitcoin --run_test="net_tests/cnode_listen_port" -- -checkaddrman=1 -printtoconsole=1`
 * which would return `["-checkaddrman=1", "-printtoconsole=1"]`.
 */
const std::function<std::vector<const char*>()> G_TEST_COMMAND_LINE_ARGUMENTS = []() {
    std::vector<const char*> args;
    for (int i = 1; i < boost::unit_test::framework::master_test_suite().argc; ++i) {
        args.push_back(boost::unit_test::framework::master_test_suite().argv[i]);
    }
    return args;
};

/**
 * Retrieve the boost unit test name.
 */
const std::function<std::string()> G_TEST_GET_FULL_NAME = []() {
    return boost::unit_test::framework::current_test_case().full_name();
};

/**
 * Quidcoin: tests that came with Bitcoin Core and cannot pass here, because they test something that
 * Quidcoin replaced on purpose. They are skipped, so that a failed test always means a real problem.
 * Everything else must pass. To run them anyway: QUIDCOIN_RUN_BITCOIN_TESTS=1 test_bitcoin
 * Quidcoin's own rules are tested in quidcoin_node_fixes_tests, pow_tests, validation_tests and
 * in test/functional (fork_test, fork4444_test, fork9999_test, dual_lwma_test, wallet_test and others).
 */
static constexpr const char* OLD_OUTPUTS{"makes or spends Bitcoin outputs (ECDSA, Taproot); Quidcoin allows only post-quantum outputs"};
static constexpr const char* BITCOIN_DATA{"compares with data made for Bitcoin (addresses, keys, network bytes, script flags, snapshots, minimum work)"};
static constexpr const char* BITCOIN_LIMITS{"counts on Bitcoin's fees, sizes or address kinds; Quidcoin's are different"};

static const std::vector<std::pair<std::string, const char*>> BITCOIN_ONLY_TESTS{
    {"baseindex_tests/baseindex_no_commit_ahead_of_flush", OLD_OUTPUTS},
    {"baseindex_tests/index_reorg_crash", OLD_OUTPUTS},
    {"baseindex_tests/index_unclean_shutdown", OLD_OUTPUTS},
    {"bip324_tests/packet_test_vectors", BITCOIN_DATA},
    {"blockfilter_index_tests/blockfilter_index_initial_sync", OLD_OUTPUTS},
    {"blockmanager_tests/blockmanager_scan_unlink_already_pruned_files", OLD_OUTPUTS},
    {"coinselector_tests/bnb_search_test", BITCOIN_LIMITS},
    {"coinselector_tests/bnb_sffo_restriction", BITCOIN_LIMITS},
    {"coinselector_tests/check_max_selection_weight", BITCOIN_LIMITS},
    {"coinselector_tests/coin_grinder_tests", BITCOIN_LIMITS},
    {"coinselector_tests/wallet_coinsresult_test", BITCOIN_LIMITS},
    {"coinstatsindex_tests/coinstatsindex_initial_sync", OLD_OUTPUTS},
    {"descriptor_tests/descriptor_test", BITCOIN_DATA},
    {"descriptor_tests/unused_descriptor_test", BITCOIN_DATA},
    {"group_outputs_tests/outputs_grouping_tests", BITCOIN_LIMITS},
    {"interfaces_tests/findCommonAncestor", OLD_OUTPUTS},
    {"key_io_tests/key_io_valid_gen", BITCOIN_DATA},
    {"key_io_tests/key_io_valid_parse", BITCOIN_DATA},
    {"mempool_fee_estimator_tests/MempoolFeeRateEstimator", BITCOIN_LIMITS},
    {"mempool_tests/MempoolSizeLimitTest", BITCOIN_LIMITS},
    {"miner_tests/CreateNewBlock_validity", OLD_OUTPUTS},
    {"miniminer_tests/miniminer_overlap", BITCOIN_LIMITS},
    {"orphanage_tests/DoS_mapOrphans", BITCOIN_LIMITS},
    {"peerman_tests/connections_desirable_service_flags", OLD_OUTPUTS},
    {"rpc_tests/rpc_rawsign", BITCOIN_DATA},
    {"script_standard_tests/bip341_spk_test_vectors", BITCOIN_DATA},
    {"script_standard_tests/script_standard_taproot_builder", BITCOIN_DATA},
    {"sighash_tests/sighash_from_data", BITCOIN_DATA},
    {"spend_tests/SubtractFee", OLD_OUTPUTS},
    {"spend_tests/wallet_duplicated_preset_inputs_test", OLD_OUTPUTS},
    {"testnet4_miner_tests/MiningInterface", BITCOIN_DATA},
    {"transaction_tests/basic_transaction_tests", OLD_OUTPUTS},
    {"transaction_tests/test_IsStandard", BITCOIN_LIMITS},
    {"transaction_tests/tx_invalid", BITCOIN_DATA},
    {"transaction_tests/tx_valid", BITCOIN_DATA},
    {"txdownload_tests/handle_missing_inputs", OLD_OUTPUTS},
    {"txindex_tests/txindex_initial_sync", OLD_OUTPUTS},
    {"txindex_tests/txindex_reorg_keeps_stale_entries", OLD_OUTPUTS},
    {"txospenderindex_tests/txospenderindex_initial_sync", OLD_OUTPUTS},
    {"txpackage_tests/noncontextual_package_tests", OLD_OUTPUTS},
    {"txpackage_tests/package_cpfp_tests", OLD_OUTPUTS},
    {"txpackage_tests/package_rbf_tests", OLD_OUTPUTS},
    {"txpackage_tests/package_sanitization_tests", BITCOIN_LIMITS},
    {"txpackage_tests/package_single_tx", OLD_OUTPUTS},
    {"txpackage_tests/package_submission_tests", OLD_OUTPUTS},
    {"txpackage_tests/package_validation_tests", OLD_OUTPUTS},
    {"txpackage_tests/package_witness_swap_tests", OLD_OUTPUTS},
    {"txvalidation_tests/tx_mempool_reject_coinbase", OLD_OUTPUTS},
    {"txvalidationcache_tests/checkinputs_test", OLD_OUTPUTS},
    {"txvalidationcache_tests/tx_mempool_block_doublespend", OLD_OUTPUTS},
    {"util_tests/message_sign", BITCOIN_DATA},
    {"util_tests/message_verify", BITCOIN_DATA},
    {"validation_block_tests/mempool_locks_reorg", OLD_OUTPUTS},
    {"validation_block_tests/processnewblock_signals_ordering", OLD_OUTPUTS},
    {"validation_block_tests/witness_commitment_index", OLD_OUTPUTS},
    {"validation_chainstate_tests/chainstate_update_tip", BITCOIN_DATA},
    {"validation_chainstate_tests/connect_tip_does_not_cache_inputs_on_failed_connect", OLD_OUTPUTS},
    {"validation_chainstatemanager_tests/chainstatemanager_activate_snapshot", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/chainstatemanager_ibd_exit_after_loading_blocks", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/chainstatemanager_loadblockindex", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/chainstatemanager_snapshot_completion", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/chainstatemanager_snapshot_completion_hash_mismatch", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/chainstatemanager_snapshot_init", BITCOIN_DATA},
    {"validation_chainstatemanager_tests/invalidate_block_and_reconsider_fork", OLD_OUTPUTS},
    {"validation_tests/test_assumeutxo", BITCOIN_DATA},
    {"wallet_tests/BasicOutputTypesTest", OLD_OUTPUTS},
    {"wallet_tests/CreateWallet", OLD_OUTPUTS},
    {"wallet_tests/ListCoinsTest", OLD_OUTPUTS},
    {"wallet_tests/RemoveTxs", OLD_OUTPUTS},
    {"wallet_tests/dummy_input_size_test", OLD_OUTPUTS},
    {"wallet_tests/scan_for_wallet_transactions", OLD_OUTPUTS},
    {"wallet_tests/wallet_disableprivkeys", OLD_OUTPUTS},
};

struct SkipBitcoinOnlyTests {
    SkipBitcoinOnlyTests()
    {
        if (std::getenv("QUIDCOIN_RUN_BITCOIN_TESTS")) return;
        namespace ut = boost::unit_test;
        for (const auto& [name, reason] : BITCOIN_ONLY_TESTS) {
            ut::test_unit* unit{&ut::framework::master_test_suite()};
            for (size_t pos = 0; pos != std::string::npos;) {
                const size_t slash{name.find('/', pos)};
                const auto id{static_cast<ut::test_suite*>(unit)->get(name.substr(pos, slash == std::string::npos ? slash : slash - pos))};
                if (id == ut::INV_TEST_UNIT_ID) throw std::runtime_error("unknown test in BITCOIN_ONLY_TESTS: " + name);
                unit = &ut::framework::get(id, ut::TUT_ANY);
                pos = slash == std::string::npos ? slash : slash + 1;
            }
            unit->add_precondition([reason](ut::test_unit_id) {
                boost::test_tools::assertion_result result{false};
                result.message() << reason;
                return result;
            });
        }
    }
};
BOOST_TEST_GLOBAL_FIXTURE(SkipBitcoinOnlyTests);
