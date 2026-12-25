# Security

Quidcoin has no company and no security team. Helpers may look at problems as volunteers, but nobody is on duty, and nobody can promise a fix or a reply. This page says what to do if you find a bug that could harm people.

Please don't send Quidcoin bugs to the Bitcoin Core developers. The exception is a bug that is also in Bitcoin Core itself: report that one to them first, using their own [security page](https://bitcoincore.org/en/contact/), and don't describe it here until they have fixed it.

## If you find a serious bug

A serious bug is one that could steal or create coins, split the chain, or stop other people's nodes.

1. **Test it only on your own private chain** (`quidcoind -regtest`), never on other people's nodes.
2. **Post in the [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0)** that you found one, and which version it is in: "I found a serious bug in version 0.5 and need someone to check it." Leave out how it works for now, because an attacker reads the topic too.
3. **Give the details in a private BitcoinTalk message** to someone who has worked on the code in public and can test it: the steps, what goes wrong and, if you have one, a fix.
4. **Post everything in the topic once a fix is out**, or after 30 days if there is none. By then people are safer knowing about it, because they can stop their nodes or wait before accepting payments.

If the bug is already being used against people, skip the waiting. Post a public warning that says what users should do now, such as "stop accepting payments" or "turn off the mining port".

If you can write a fix, you may publish it yourself. You don't need permission. Section 6 of [RUN-QUIDCOIN.md](RUN-QUIDCOIN.md) explains how to build and publish a release that people can check.

## Smaller bugs

Post them in the same BitcoinTalk topic, with all the details. Bugs aren't handled on GitHub. Anyone who joins can fix one.

## If you use Quidcoin

- Only the newest version gets attention. Older versions get no fixes.
- Be careful with "urgent security updates" from strangers. Check who made the update, whether the source code is there, and what other people who run nodes say about it.
- Nobody needs your private key, wallet file or password to fix a bug.
- Every node warns you if a canary coin moves, which would mean that part of the cryptography is broken. See section 8a of the [whitepaper](WHITEPAPER.md). There is no paid bug bounty.
