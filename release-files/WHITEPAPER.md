---
title: "Quidcoin (QDC): design, limits and rules"
subtitle: "Whitepaper v0.6, December 2026"
---

*Version 0.5 of this paper is text 7 in the Quidcoin chain. That copy can never change. This newer version adds the rules from block 9,999 and corrects some wording in Sections 6, 7 and 9.*

**Abstract.** Quidcoin is a proof-of-work coin with only post-quantum signatures, two mining puzzles (RandomX and SHA-256d), a fixed supply of just under 111 million coins, and no premine or admin keys. This paper describes its rules, its limits and its threat model.

# 1. What Quidcoin is

Quidcoin is a proof-of-work coin made from Bitcoin Core v32.1 with a small number of deliberate changes: every signature is post-quantum (SLH-DSA for "Vault" addresses, ML-DSA for "Fast" addresses), blocks are mined with two puzzles side by side (RandomX for CPUs, SHA-256d for SHA-256 chips such as small home miners), a block comes about every 5 minutes, and the supply is fixed at just under 111 million coins. There was no premine, there is no special reward for anyone and no admin key. The first block created no coins. The computer of the person who started Quidcoin mined the first blocks, about 77 of them (about 63 QDC in total), in the hour before the software was public. After that, anyone could mine under the same rules. The name comes from *quid pro quo*, "something for something": like gold, a coin is mined, bought or sold by mutual agreement, and nobody is owed anything.

# 2. Design principles

1. **Simple rules, close to maths and physics.** Fewer rules mean fewer bugs. Every extra feature has to earn its place.
2. **No one gets an advantage.** No premine, no admin keys, no special miner rewards. Early blocks were easy to find, so they paid very little (slow start, Section 3).
3. **Quantum-safe from block 1.** No coin can ever sit behind a key that a future quantum computer could break.
4. **Small chain.** Block size is bounded and nodes can prune old data.
5. **Portable and re-implementable.** Standard C++, a written protocol spec (Section 9), reproducible builds as a goal.
6. **Honesty over marketing.** Limits and risks are written down as clearly as the features.
7. **Nobody to trust or maintain.** No company, no market role. From 0.4 the program knows two Tor seed nodes only to find its first peers; after that nodes learn each other by themselves (every node is a seed, `addnode`, on-chain node announcements, DNS seeds anyone may run). Tor is the default, clearnet a choice.

# 3. Coins and emission

| Item | Value |
|---|---|
| Ticker | QDC (1 QDC = 100,000,000 base units) |
| Maximum supply | 111,000,000 QDC cap (actual total ≈ 110,999,988.45 because of rounding down and the slow start) |
| Block time target | 5 minutes overall (each of the two puzzles targets 10 minutes from block 3,000) |
| First full reward | 21.14285714 QDC (= 37,000,000 / 1,750,000, rounded down) |
| Reward change | multiplied by 2/3 (integer maths, rounded down) every 1,750,000 blocks (≈ 16.6 years) |
| Each era releases | one third of what remains (era 1: 37M, era 2: ≈24.7M, ...) |
| End of new coins | after about 52 eras, ≈ 865 years; ≈ 99% mined in ≈ 190 years |
| Genesis block | reward 0, output unspendable (OP_RETURN). Message: "Quid pro quo: something for something, on mutual ground." |
| Mined coins spendable after | 500 blocks (≈ 41.7 hours) |
| Slow start | block h below 1,000 paid full reward × h / 1,000, so the first miners could not grab a big share before others joined |
| Starting difficulty | the easiest possible; LWMA raised it within the first blocks |

The reward is the same whichever puzzle finds the block, so adding SHA-256 mining did not change the supply or the schedule. When the reward becomes very small, miners will be paid mainly by fees, as in Bitcoin. Whether fees will be enough is an **open question** (Section 7).

# 4. Mining

**Two puzzles from block 3,000.** Before block 3,000 only RandomX was used. From block 3,000 a block can be solved with either:

- **RandomX v1.2.1** (as used by Monero), unchanged: made so ordinary CPUs are efficient.
- **SHA-256d** (as used by Bitcoin): so SHA-256 chips, including small home devices, can take part.

Each puzzle has **its own difficulty**, adjusted separately so that each one finds about one block every 10 minutes. Whoever finds a valid block first gets it. There is no extra balancing rule. A block says which puzzle it used with one header version bit (0x100 = SHA-256d).

**Which chain wins.** Work from the two puzzles cannot be added directly (one SHA-256 hash is much cheaper than one RandomX hash). After block 3,000 each block's work counts as √(its own work) × √(the other puzzle's latest work). From block 9,999 long runs of one puzzle count without the other puzzle's older work: a SHA-256d block after 3 or more SHA-256d blocks in a row, and a RandomX block after 6 or more RandomX blocks in a row. This way neither puzzle can outweigh the other just by being cheap to compute, and miners of only one puzzle cannot rewrite the chain.

**Honest limits.** Exact CPU = GPU = chip equality is impossible. RandomX narrows the gap between big and small CPU miners; it does not remove it. The SHA-256 side can be mined by any Bitcoin mining farm: a large farm could take most SHA-256 blocks. The work rule above limits how much that alone can rewrite, but it does not make an attack impossible (Section 7).

**Difficulty.** LWMA (linearly weighted moving average) over the last 60 blocks of the same puzzle, recalculated every block. One solve time counts as at most 6 times its target: 30 minutes before block 3,000, 60 minutes per puzzle since then. Every block's time must be later than the previous block's and at most 15 minutes ahead of real time.

**Emergency rule (from block 1,400).** If no block has been found for 2 hours, the required difficulty halves, and halves again for each further 2 hours (never below the easiest level). This stops the chain freezing if most miners leave at once. From block 3,000 it works per puzzle (2 hours since that puzzle's last block). In the LWMA average such an eased block counts only partly, so difficulty does not crash afterwards. From block 9,999 it also never counts as harder than normal.

**Mining software.** The node itself can mine with RandomX (`-mine=<address> -minethreads=<n>`, or `-mineaddressfile=<file>` to rotate through many addresses). For SHA-256 devices the node has a built-in stratum server (`-stratum=3333`); the device's user name is the payout address. RandomX mining needs ≈ 2.1 GiB RAM; checking blocks needs ≈ 256-768 MiB. Pools are allowed; nothing stops them.

# 5. Transactions and signatures

There are two kinds of address. Both are post-quantum.

| | **Vault** (`qd1z...`) | **Fast** (`qd1r...`, from block 3,000) |
|---|---|---|
| Signature | SLH-DSA-SHA2-256s (NIST FIPS 205, level 5) | ML-DSA-65 (NIST FIPS 204, level 3) |
| Based on | only SHA-2 hashes | lattice maths |
| Signature size | 29,792 bytes | 3,309 bytes |
| Public key | 64 bytes | 1,952 bytes |
| One-input payment | ≈ 30 KB | ≈ 5.5 KB |
| Use | savings, long-term | everyday payments |

- **Post-quantum only (consensus rule):** every output must be a Vault output (witness v2), a Fast output (witness v3) or an OP_RETURN data output. Old Bitcoin-style outputs are rejected by every node.
- **Lock types:** pay to one key (Vault or Fast), and 2-of-3 multisig (Vault keys). Nothing else.
- **What is signed:** the standard segwit (BIP143) "sign all" message, covering amounts, all inputs and all outputs, with context "Quidcoin" so signatures cannot be reused elsewhere.
- **Escape rule for Fast addresses.** ML-DSA is newer and rests on harder-to-judge maths than SLH-DSA. The fourth canary (C4, Section 8a) is locked by an ML-DSA key nobody has. If C4 is ever spent, every node marks ML-DSA as broken: from the next block on no new Fast outputs are allowed, and Fast coins may only be sent to Vault addresses. **Honest limit:** this is an alarm and a stop, not a full rescue. Whoever broke ML-DSA could still race owners to move Fast coins, and C4 only works if someone has put coins in it. Savings are safer in Vault addresses.
- **Time-locked payment:** a payment can be signed now so that nodes accept it only from a chosen block or date (the transaction's lock time, as in Bitcoin). Useful for inheritance. **Honest limit:** the lock is on that payment, not on the coins. Until it is in a block, the owner can cancel it by spending the coins another way. Quidcoin has no output that locks coins against their own owner.
- **Fees:** a free market per byte, as in Bitcoin; very small outputs (dust) are not relayed. From block 5,555 every payment must pay at least 1 base unit per virtual byte (a consensus rule, so a miner cannot fill blocks with free junk). One signature per address: if a payment spends several coins of the same address, only one input has to carry the signature (about 30 KB saved per extra coin).
- **Keys:** each user holds their own keys. Lose the key, lose the coins; anyone with the key can spend. There is no recovery, by design.

**Text on the chain (from block 3,000).** Any transaction may store text or data in OP_RETURN outputs, for example a file fingerprint (timestamp). The rule:

- Fee for text = **1/3 of the block reward for every 10 KB**. Until block 5,555 it is rounded up to whole 10 KB; from 5,555 it is counted in 100-byte steps (a 40-byte fingerprint pays about 0.07 QDC instead of about 7 QDC).
- That fee goes to later miners, not the block that includes it, so a miner gains little by adding its own text. Until 5,555 the next block gets all of it; from 5,555 each of the next 10 blocks gets 1/10 (a miner with 30% of the hashrate gets all 10 only 0.0006% of the time).
- At most 1 MB of text per transaction and 1 MB per block, so the rest of each block stays free for payments. From block 9,999 the text a miner puts into its own reward transaction counts too, except the first 1,000 bytes.

# 6. Size and speed

| Item | Value |
|---|---|
| Block limit | from block 3,000: 2,000,000 bytes, of which at most 1 MB text (before: 2,000,000 weight units) |
| Payments per block | ≈ 60-66 Vault, or ≈ 350 Fast |
| Throughput | ≈ 0.2 (Vault) to ≈ 1.2 (Fast) payments per second |
| Worst-case growth | ≈ 210 GB per year if every block is full |
| Keeping it small | pruning (`-prune`) deletes old blocks after checking them |

This is slow on purpose: quantum-safe signatures cost space. Faster layers (for example payment channels) would be a later, separate decision.

# 7. Threat model: what can go wrong

**Who might attack:** miners who cheat on time or difficulty, anyone renting CPU or SHA-256 power, botnets, people flooding nodes with junk data, network attackers who try to isolate a node, and in future a quantum computer.

| Threat | Status | What protects you, and the honest limit |
|---|---|---|
| **51% attack** (most of the hash power rewrites recent blocks) | Tested: an attacker with more work CAN reverse recent blocks | A limit of every proof-of-work coin; small coins are most exposed. Rented CPU, botnets and Bitcoin SHA-256 farms are all possible sources. How long to wait is your choice: an unconfirmed payment can be taken back, 6 confirmations are safer for small payments, and more than 100 (about 9 hours) for large ones. No checkpoints. Node-local defences (not consensus): refusal of reorgs deeper than 100 blocks, a rising work requirement for deeper reorgs, a late-block penalty against secret chains, and no automatic switch, 6 or more blocks deep, to a chain with less than half of our work on one of the two puzzles. In our simulation with the block 9,999 rules, a miner of only one puzzle could not undo blocks, even with 1,000 times the honest speed. A miner who is far stronger on one puzzle and also has a real share of the other still can. |
| One puzzle's miners overpower the other | Reduced | Square-root work rule (Section 4). Still, a very large SHA-256 or RandomX miner can win many blocks on its side. |
| Most miners leave suddenly | Handled | Emergency difficulty rule (2-hour halving). |
| Double spend of unconfirmed payment | Tested | A payment without confirmations can be replaced, so waiting for a block is safer. |
| Invalid blocks (wrong work, extra reward, bad output, bad time, text fee wrong) | Tested, rejected | Every node checks every rule. |
| Time-warp games | Tested | Each block must be later than the last, and at most 15 minutes ahead of real time. A miner can still nudge difficulty a little. |
| Header spam | Tested | A chain of headers that starts far back must show real proof of work before any of it is stored. While difficulty is low, real headers stay fairly cheap. |
| Eclipse attack (surrounding a node with attacker peers) | Reduced, not solved | You can connect to peers you know (`addnode`) and use Tor-only mode. |
| Quantum computer | Designed against | Only post-quantum signatures. Risk: a bug in how we use them. |
| ML-DSA turns out weak | Partly handled | Escape rule via canary C4; savings are safer in Vault. |
| **Bugs in our own code** | **Main risk** | Not yet expert-reviewed. Solution: all code is open for anyone to review; every change passes its tests 3 times plus fuzzing, sanitizers and an AI code review; canaries and the node alarm show crypto breaks on-chain; the public failure list (8b) says what counts as failure; fixes ship as published updates (Section 8). Outside review is invited. |
| Lost or stolen keys | User's responsibility | No recovery exists. |
| Fees too low in the far future | Open question | Same as Bitcoin. |
| Mining centralisation | Partly addressed | Two puzzles, built-in miner, slow start. Big miners can always split into many addresses; no rule can stop that. |

# 8. Rules for future upgrades

1. **No one can change the rules for you.** There are no admin keys. A rule change only happens if people choose to run new software.
2. **Fixed:** the 111M supply cap, the emission schedule, no premine, no special rewards. Anyone may write software that changes these, but that makes a different coin. A different name keeps people from mixing the two up.
3. **What happened so far, plainly:** three hard forks were made early in the chain's life, at block 1,400 (emergency difficulty), block 3,000 (two puzzles, Fast addresses, text rule) and block 5,555 (cheaper data in small steps, minimum fee by size, shared signatures, at most 3 SHA-256d blocks in a row). Each was announced before its height, tested 3 times, published with code and files, and needed everyone to update. This was fast because the chain was very young. A fourth, at block 9,999, corrects mistakes found by a code review in December 2026: the work of long runs of one puzzle, the difficulty after a very late block, and text in the reward transaction. It is a bug fix (rule 5 below), so its lead time is short.
4. **From now on, the aim is slower:** a written public proposal with reasons, tests, open review, and a long announced lead time before any switch height. Soft forks (tightening rules) are preferred.
5. **Bugs:** a serious bug may need a fast fix, published with a full explanation. The aim is that no fix moves or freezes anyone's coins. Nobody can promise that for others, but each person can choose not to run a version that does.
6. **If a signature scheme breaks:** a new scheme would be added as a new address type and users would move their own coins. No automatic move, no confiscation.

# 8a. On-chain canaries: the only bounty

There is **no private bounty and no person who pays anyone**. Coins can be sent to addresses whose keys nobody has (each built from a public hash anyone can recompute). They can only move if part of Quidcoin's cryptography is broken. Whoever breaks one takes those coins, and that spend is the public report: every node shows a "CANARY MOVED" warning (`getcanaryinfo`).

| Canary | Moves only if |
|---|---|
| C1 single Vault key | SLH-DSA, SHA-2 or the single-key check is broken |
| C2 2-of-3 Vault | SLH-DSA, SHA-2 or the multisig check is broken |
| C3 program hash | a SHA-256 preimage is found, or the address rule has a bug |
| C4 Fast key | ML-DSA is broken (also switches on the escape rule, Section 5) |

Anyone may fund a canary with any amount, or none. A consensus rule caps all four canaries (C1-C4) together at **1,000 QDC**. There is no target and no promise. Canaries only catch cryptography breaks, and silence proves nothing: an attacker may stay quiet.

# 8b. Public failure list (no payouts)

If any of these happens, Quidcoin has failed, or is unsafe until fixed. Anyone can check each with normal node commands.

| # | Failure |
|---|---|
| F1 | Any canary coin moves |
| F2 | A reorg deeper than 100 blocks on the public network |
| F3 | More coins exist than the schedule allows (`gettxoutsetinfo`) |
| F4 | Two honest node versions disagree on the chain |
| F5 | A remote peer can crash or freeze a node |
| F6 | Coins spent without the owner's key |

# 9. Short protocol spec (for anyone who wants to build their own node)

Everything not listed here is the same as Bitcoin Core v32.1.

| Item | Value |
|---|---|
| Magic bytes | main `f5c1d0b7`, regtest `fbc2d1b8` |
| Ports | P2P 27333 / RPC 27332 (main) |
| Genesis | hash d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7, merkle root 21776d1d4d99188a54134019a2944bf505b52ead9245e7674561a0868669b807, time 1796405265, nonce 0, nBits 0x2000ffff (= powLimit), output value 0 OP_RETURN |
| Proof of work | RandomX v1.2.1 of the 80-byte header; key = hash of the block at height 0 for h ≤ 2,112, else `floor((h - 65) / 2048) * 2048`. From height 3,000, header version bit 0x100 set means SHA-256d instead |
| Difficulty | LWMA, N = 60 (per puzzle after 3,000), T = 300 s before 3,000 and 600 s per puzzle after; solve times clamped to [1, 6 × T] s, so 1,800 s before 3,000 and 3,600 s after. The first SHA-256d block starts from nBits 0x1a7fffff. Emergency: from 1,400, if block time ≥ previous (same-puzzle) block + 2 h, target × 2 per full 2 h, up to powLimit; in the average, a block with s > 2 such doublings counts with target / 2^(s - 2), so 4× easier than normal. If its target was cut to powLimit this counts it harder than that, even harder than normal; from 9,999 such a block counts with at least the average target of the window's other blocks (powLimit if there are none). Before 9,999 the search for a puzzle's older blocks stops after 20,000 blocks; from 9,999 it has no limit |
| Chain work after 3,000 | isqrt(own work) × isqrt(latest work of the other puzzle, looking back up to 10,000 blocks; if there is none, the work of powLimit for RandomX or of 0x1a7fffff for SHA-256d). From 9,999: for a SHA-256d block whose 3 previous blocks are all SHA-256d, and for a RandomX block whose 6 previous blocks are all RandomX, the other puzzle's work is that of powLimit |
| Subsidy | `s0 = 2,114,285,714` base units. If h < 1,000: `floor(s0 × h / 1,000)`. Else era `e = floor((h − 500) / 1,750,000)`, `s = s0`, then `s = floor(s × 2 / 3)` e times |
| Coinbase maturity | 500 blocks |
| Block size | before 3,000: weight ≤ 2,000,000; from 3,000: weight ≤ 8,000,000 and serialized size ≤ 2,000,000 |
| Allowed outputs | witness v2 (32-byte program), witness v3 from 3,000 (32-byte program), or OP_RETURN |
| Vault single key | v2 program = SHA256("Quidcoin/pq-key" ‖ pk64); witness [sig, pk]; SLH-DSA-SHA2-256s |
| Vault 2-of-3 | v2 program = SHA256("Quidcoin/pq-2of3" ‖ pk1 ‖ pk2 ‖ pk3); witness [s1, s2, s3, pk1, pk2, pk3], exactly two signatures |
| Fast key | v3 program = SHA256("Quidcoin/mldsa-key" ‖ pk); witness [sig, pk]; ML-DSA-65 |
| Signing | pure mode, context "Quidcoin", message = BIP143 SIGHASH_ALL digest, scriptCode = the output script itself (OP_2 or OP_3 and the 32-byte program), no sighash byte after the signature |
| Text fee (from 3,000) | each non-coinbase tx pays ceil(OP_RETURN script bytes / 10,000) × floor(subsidy / 3) extra; the coinbase may claim normal fees − this block's text fees + previous block's text fees. ≤ 1,000,000 text bytes per tx and per block (non-coinbase). From 9,999 the coinbase's OP_RETURN script bytes above 1,000 count in the block's limit too |
| Text fee (from 5,555) | floor(ceil(bytes / 100) × floor(subsidy / 3) / 100); the coinbase may claim normal fees − this block's text fees + 1/10 of the text fees of each of the previous 10 blocks (remainder at the 10th; block 5,555 gets block 5,554's whole fee) |
| Size fee (from 5,555) | every non-coinbase tx pays ≥ text fee + 1 base unit × virtual size; after a C4 break, the size part of a Fast → Vault move is capped at 1,000 |
| Shared signature (from 5,555) | a witness of one 2-byte little-endian item n means: same scriptPubKey as earlier input n, which carries the full witness |
| SHA-256d streak (from 5,555) | at most 3 SHA-256d blocks in a row, unless the last RandomX block is ≥ 2 hours older (or none in the last 1,000 blocks) |
| ML-DSA escape | from the block after canary C4 is spent: no new v3 outputs, and a tx with a v3 input may only have v2 outputs |
| Node-local (not consensus, 0.6.2) | all limits count only our blocks that arrived live (at most 30 min after their own time; remembered across restarts; at most 6 + one per 150 s since the first of them); a node is synced only above the work of block 7500; max reorg 100 blocks; reorg cost × (1 + 0.09d + 0.001d²) at depth d, plus the work of each of our blocks for which the other chain was late (its first block > 120 s after ours, or its block at the same height > 30 min after ours); from 6 blocks deep, at least half of our own work on each puzzle where we have 2 or more blocks; Switch offered only when another chain has ≥ 4× work for 6 hours |
| Canary cap | coins held by C1-C4 together ≤ 1,000 QDC |
| Addresses | bech32m, HRP `qd` (main) / `qdrt` (regtest) |
| Block time | later than the previous block's time, and at most 15 minutes ahead of real time (Bitcoin: 2 hours) |
| Signature operations | at most 40,000 per block (Bitcoin: 80,000); Vault and Fast inputs count as 0 |
| Canary keys | C1 pk64 = SHA512("Quidcoin canary single-key"). C2 pk1, pk2, pk3 = SHA512("Quidcoin canary 2of3 key 1"), and the same with 2 and 3. C3 v2 program = SHA256("Quidcoin canary program"). C4 pk = SHA512("Quidcoin canary ML-DSA-65 public key" ‖ byte i) for i = 0, 1, 2, ..., joined and cut to 1,952 bytes |
| Checkpoints | none |

*Licence of this paper and the code: MIT. Credits: Bitcoin Core developers (base code), RandomX authors, slhdsa-c and mldsa-native authors.*
