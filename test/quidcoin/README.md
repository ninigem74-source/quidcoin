# Quidcoin tests

These tests cover the rules and tools that Quidcoin added to Bitcoin Core. Each one starts its own private test chain (`-regtest`) in a temporary folder. They never touch the real chain or your wallet.

Build the programs first (see `RUN-QUIDCOIN.md`, section 6). You need Python 3 and nothing else. From the main folder:

    python3 test/quidcoin/fork4444_test.py build/bin

Each test prints PASS or FAIL per check and a total at the end.

| Test | What it checks | Checks |
|---|---|---|
| `phase4c_emergency.py` | Block 1400 rule: difficulty falls when no block comes for 2 hours | 14 |
| `fork_test.py` | Block 3000 rules: two kinds of mining, Fast addresses, text fee, block size | 27 |
| `dual_lwma_test.py` | Each kind of mining has its own difficulty, compared with a Python copy of the rule | 4 |
| `stratum_test.py` | The built-in mining server for SHA-256 miners | 14 |
| `getblocktemplate_algo_test.py` | SHA-256 or RandomX work for outside pool software, and blocks mined outside the node | 10 |
| `wallet_test.py` | Fast addresses, text, key import, time lock and file stamp in the wallet | 17 |
| `fork4444_test.py` | Block 5555 rules (first planned for block 4444), chain-split warning, node announcements | 50 |
| `fork9999_test.py` | Block 9999 rules, and a node that updates after the fork (needs an older version as second argument) | 7 |
| `wallet05_test.py` | Signed messages, escrow, inheritance, certificate check, payment request | 47 |

## Unit tests

Tests that came with Bitcoin Core, changed where Quidcoin's rules are different. Build with `-DBUILD_TESTS=ON`, then:

    build/bin/test_bitcoin

Tests that can only work with Bitcoin (its old signatures, addresses, test data or limits) are skipped and print the reason with `--log_level=test_suite`. The list is in `src/test/main.cpp`. A failed test is a real problem, please report it. To run the skipped ones anyway, set `QUIDCOIN_RUN_BITCOIN_TESTS=1`; they will fail.

`blk.py` and `fork_test_lib.py` are helpers.

If you add a rule, copy the closest test and change it. Check the block before the fork height, the first block after it, and blocks that break the new rule.
