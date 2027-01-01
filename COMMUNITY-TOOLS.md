# Mine, and use the chain in real life

Quidcoin has no company, no owner and no official services. If you want something, build it and run it yourself, on clearnet or Tor, as you wish.

## 1. Most wanted: a web wallet with all real uses

**First version: [web-wallet](web-wallet)** (receive, send, sign a message, stamp a file). Wanted now: people who run it for others, and the missing parts below.

A website where anyone can use Quidcoin without installing a wallet:

* Keys are made and every payment is signed inside the visitor's browser. The site never sees or holds the keys.
* All real uses from the site: pay, file fingerprint and check, signed message, 2-of-3 shared vault, time-locked payment, text.
* The builder runs a Quidcoin node behind the site to read balances and send payments to the chain.
* **Mine from the browser.** A Start button mines RandomX in the visitor's browser, paying to the visitor's own address. It is slow (browser light mode), and it must only run while the visitor has pressed Start, never hidden.
* **Option: ask for QDC.** A visitor posts a request (their qd1 address and a short note). Requests show on the site's explorer page, so miners and holders can see them and send some if they wish.

Nothing is owed back. The idea is simple: **mine, and use the chain in real life**. A requester gives back by using the coins for a real use: a payment, a file fingerprint, a signed message.

If you build on it or write your own, please make the code open, so that anyone can run it with their own node.

## 2. Other ideas

* A chat where people meet and talk, with messages deleted after 48 hours
* A faucet, a shop plugin, a phone app, another explorer

## Only uses the software checks itself

Please build on things the chain verifies for both sides and that can't be undone once in a block:

* Payments (Fast qd1r and Vault qd1z)
* File fingerprints, public or private, and checking them
* Signed messages (prove an address is yours)
* 2-of-3 shared vault
* Time-locked payments (final once in a block)
* Text kept in the chain

Nothing that needs trust in a person.

## Resources

* Node commands (JSON-RPC) for programs and AI: [PROGRAMS-AND-AI.md](PROGRAMS-AND-AI.md)
* Chain rules: [WHITEPAPER.md](WHITEPAPER.md)
* Explorer and mirror code (MIT): https://github.com/ninigem74-source/quidcoin-explorer
* Seed nodes, and how to add yours: [SEEDS.md](SEEDS.md)

Whoever runs a service is responsible for it and for the law where they live. Share what you build in the BitcoinTalk topic: https://bitcointalk.org/index.php?topic=5602219.0

No guarantees and no promise of value.
