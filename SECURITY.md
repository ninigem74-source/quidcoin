# Security

Quidcoin has no company and no security team. Helpers may look at problems as volunteers, but nobody is on duty, and nobody can promise a fix or a reply. This page says what to do if you find a bug that could harm people.

The Bitcoin Core developers don't work on Quidcoin. If a bug is also in Bitcoin Core itself, it helps many more people to tell them first, using their own [security page](https://bitcoincore.org/en/contact/), and to wait here until they have fixed it.

## If you find a serious bug

A serious bug is one that could steal or create coins, split the chain, or stop other people's nodes.

How you share it is your choice. A safer way is this:

1. **Test it on your own private chain** (`quidcoind -regtest`), so that nobody else's node is hurt.
2. **First say only that you found one**, in the [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0), and which version it is in.
3. **Show the details in private** to someone who can check them.
4. **Tell everyone when it is fixed**, or after 30 days if it isn't.

The reason: if all the details are public at once, a thief can use them before anyone fixes the bug.

If the bug is already being used against people, waiting doesn't help. A public warning is better, one that says what users should do now, such as "stop accepting payments" or "turn off the mining port".

If you can write a fix, you may publish it yourself. You don't need permission. Section 6 of [RUN-QUIDCOIN.md](RUN-QUIDCOIN.md) explains how to build and publish a release that people can check.

## Smaller bugs

You can post them in the same BitcoinTalk topic, with all the details. Bugs aren't handled on GitHub. Anyone who joins can fix one.

## If you use Quidcoin

- Only the newest version gets attention. Older versions get no fixes.
- Be careful with "urgent security updates" from strangers. Check who made the update, whether the source code is there, and what other people who run nodes say about it.
- Nobody needs your private key, wallet file or password to fix a bug.
- Every node warns you if a canary coin moves, which would mean that part of the cryptography is broken. See section 8a of the [whitepaper](WHITEPAPER.md). There is no paid bug bounty.
