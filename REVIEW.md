# Review Quidcoin: a small job for a volunteer

Quidcoin is Bitcoin Core v32.1 with changed rules. The changes were written with AI assistance. Nobody outside the project has audited them. This page shows where to look, so that you don't have to read all of Bitcoin Core.

There is no payment and no bounty. Even one hour on one question helps. "I looked at X and found nothing" is also a useful answer.

## See only what changed

    git clone --depth 1 -b v32.1 https://github.com/bitcoin/bitcoin.git
    git clone --depth 1 https://github.com/ninigem74-source/quidcoin.git
    git diff --no-index bitcoin/src/validation.cpp quidcoin/src/validation.cpp

The rules every node must agree on are mostly in these files, about 1,750 added lines together:

| Files in `src/` | Lines added | What they do |
|---|---|---|
| `script/pqsig.*`, `script/interpreter.*` | 265 | Check SLH-DSA and ML-DSA signatures, 2-of-3, one signature shared by several inputs |
| `pow.*`, `chain.*` | 547 | RandomX and SHA-256d mining, two difficulties, chain work |
| `consensus/` | 178 | Reward, data fee, limits |
| `validation.*` | 654 | Fee sharing, canary coins, reorg limit, chain switch |
| `kernel/chainparams.cpp`, `policy/policy.cpp`, `headerssync.cpp` | 103 | Settings, relay rules, header sync |

The cryptography libraries come from other projects, and you can compare them too. When we compared the C and C++ source folders on 28 December 2026, RandomX matched its upstream repository just after v1.2.1, mldsa-native matched v2.1.0, and slhdsa-c differed in one line (a removed debug include). So the likelier place for a mistake is how Quidcoin uses them.

The intended rules are in the table at the end of [WHITEPAPER.md](WHITEPAPER.md). If the code and the table disagree, that is a finding.

## Five questions

1. **Shared signature.** From block 5555, an input can point to an earlier input with the same address instead of carrying its own signature (`CheckPQSharedSig` in `script/interpreter.cpp`). Can this ever let someone spend a coin the owner didn't agree to spend? The signed hash is BIP143, which commits only to the amount of the input that carries the signature. Does that cause harm here, for example to an offline signer?
2. **Coin creation.** Data fees are paid out over the next 10 blocks. Can a miner ever claim more than the rules allow, for example around block 5555 or after a reorg?
3. **Two kinds of mining.** Chain work multiplies the square roots of both kinds of work. Can someone with only one kind make a chain look heavier than it should? Can block times be used to push either difficulty down?
4. **Chain splits.** Nodes refuse to undo more than 100 blocks, and deep reorgs cost extra work. These are local choices, not shared rules. Can an attacker use them to keep honest nodes apart?
5. **Crashes.** Can a block, transaction or header from a stranger crash a node or keep it busy, for example with large signatures or RandomX checks?

## Run the tests

Build it as in section 6 of [RUN-QUIDCOIN.md](RUN-QUIDCOIN.md). The Quidcoin tests are in [test/quidcoin](test/quidcoin). They use a private test chain. We wrote them ourselves, so they can miss what we missed.

## Tell us what you find

- **Something that could steal or create coins, split the chain or stop nodes:** please read [SECURITY.md](SECURITY.md) first. Say only that you found something, and keep the details private until it is fixed.
- **Everything else, and "I found nothing":** post it in the [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0), with the version and the files you read.

One review doesn't make Quidcoin safe, and we won't call it "audited" because of one.
