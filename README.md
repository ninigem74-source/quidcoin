# Quidcoin (QDC)

<a href="logo"><img src="logo/quidcoin-symbol.png" alt="Quidcoin symbol" width="120"></a>

**UPDATE before block 9999 (about 12 January 2027).** New rules start there. Install [Wallet 0.6.2](release-files/Quidcoin-Wallet-Setup.exe) or node 0.6.2 from [release-files](release-files) before that block. Version 0.6 also fixes security problems in the node itself, so please update now and don't wait for the block. Your coins and keys stay. [What changes and why](#block-9999-update-hard-fork)

This notice is also saved in the chain itself, in block 7395: [QUIDCOIN UPDATE NOTICE: VERSION 0.6 BEFORE BLOCK 9999](chain-texts/UPDATE-NOTICE-0.6.txt), with the fingerprints of the 0.6 files. [See it in the explorer](https://ninigem74-source.github.io/quidcoin-explorer/block-7395.html#tx-a0bcd3d098378f13758b5f647d168b2a07a5509084884012027f956c44b54e83)

**Already on 0.6? You are ready for block 9999 and don't have to do anything.** Versions 0.6.1 and 0.6.2 have the same rules.

**New in 0.6.2 (1 and 2 reported by dramallama, thank you):**

1. A new node can no longer be held on a false chain that it met before the real one. It does not count itself as synced below the work of block 7500, and its chain-switch limits count only blocks it saw arrive live. **Setting up a new node? Use 0.6.2.** Nodes that are already synced were not affected.
2. The built-in mining server cleans up after miners that disconnect, and it turns a miner away instead of stopping the node when the computer has no room for more.

After the update, the 100-block limit needs about 8 hours online before it works fully again. Blocks that a node missed while offline are not covered by it.

**New in 0.6.1:**

* The node now tells its own version: `/Quidcoin:0.6.1/` to other nodes, and `v0.6.1` with `-version`. Version 0.6 and older show `/Satoshi:32.1.0/`.
* `getblocktemplate` can give SHA-256 work to outside pool software: `quidcoin-cli getblocktemplate '{"rules":["segwit"],"algo":"sha256d"}'`. Without `algo` it gives RandomX work, as before.
* The unit tests (`-DBUILD_TESTS=ON`) fit Quidcoin. Tests that only make sense for Bitcoin are skipped, each with its reason, so a failed test means a real problem.

The fingerprints in block 7395 are those of the 0.6 files. Those files stay [here](https://github.com/ninigem74-source/quidcoin/tree/f58a9f1/release-files).

## Download version 0.6.2

Choose one. You don't need both.

| | For whom | Download |
|---|---|---|
| **Wallet** (a window, with its own node and Tor inside) | Most people on Windows | [Quidcoin-Wallet-Setup.exe](https://github.com/ninigem74-source/quidcoin/raw/main/release-files/Quidcoin-Wallet-Setup.exe) |
| **Node alone, Windows** (no window, commands only) | Miners and node runners | [Quidcoin-windows-x64.zip](https://github.com/ninigem74-source/quidcoin/raw/main/release-files/Quidcoin-windows-x64.zip) |
| **Node alone, Linux** | Servers and PCs | [Quidcoin-linux-x86_64.tar.gz](https://github.com/ninigem74-source/quidcoin/raw/main/release-files/Quidcoin-linux-x86_64.tar.gz) |
| **Node alone, ARM64** | Phones (Termux with Debian) and small boards | [Quidcoin-linux-aarch64.tar.gz](https://github.com/ninigem74-source/quidcoin/raw/main/release-files/Quidcoin-linux-aarch64.tar.gz) |

Check your download against [SHA256SUMS.txt](release-files/SHA256SUMS.txt). Source code: [quidcoin-source.zip](https://github.com/ninigem74-source/quidcoin/raw/main/release-files/quidcoin-source.zip).

## About

A peer-to-peer proof-of-work coin, based on Bitcoin Core. Experimental software, built with AI assistance. Not audited. No guarantees.

Whitepaper: [WHITEPAPER.md](WHITEPAPER.md)
The texts saved in the chain itself, letter for letter: [chain-texts](chain-texts)
Run a node, a seed, an explorer or your own version: [RUN-QUIDCOIN.md](RUN-QUIDCOIN.md)
Found a serious bug? Read [SECURITY.md](SECURITY.md) first
Using Quidcoin from programs and AI (payments, file fingerprints, signed messages): [PROGRAMS-AND-AI.md](PROGRAMS-AND-AI.md)
Wanted, built and run by the community (web wallet with all real uses, browser mining, QDC requests): [COMMUNITY-TOOLS.md](COMMUNITY-TOOLS.md)

* 5-minute blocks; total supply just under 111,000,000 QDC; reward 21.14285714 QDC after a 1,000-block slow start, × 2/3 every 1,750,000 blocks.
* Mining: RandomX (CPU), and from block 3000 also SHA-256d (SHA-256 machines). Each has its own difficulty, adjusted every block.
* Post-quantum signatures only: SLH-DSA (NIST FIPS 205, Vault addresses qd1z) and, from block 3000, ML-DSA-65 (FIPS 204, Fast addresses qd1r).
* No premine, no admin keys. From 0.4 the node uses Tor by default and knows two seed nodes (see [SEEDS.md](SEEDS.md)); clearnet is your choice (`network=clearnet`).
* Genesis block: d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7

Files: programs for Windows x64, Linux x86_64 and Linux ARM64, the source code (build it yourself on macOS), and a short manual. Check every download against SHA256SUMS.txt.

The first release's SHA256SUMS.txt (sha256 a85ca45dc5a7101e7c30e3c8c7e0be3b34c227c7f1b3fe9fff692236b1887c25) is recorded in the coinbase of block 81 (369c2bee48456fad80cbe7bd8500e5382684df642d7acd48138e3449b950a02e); an earlier one in block 75. The current SHA256SUMS.txt is newer (version 0.6.1).

<a id="new-in-wallet-05-real-life-uses"></a>
## Real-life uses in the wallet

These tools came with Wallet 0.5 and are in Wallet 0.6. Install `release-files/Quidcoin-Wallet-Setup.exe` over the old wallet (your coins stay). Every tool is in **File > Quidcoin tools...** and also works from PowerShell without the wallet window. Step by step: [Quidcoin-Wallet-0.5-Manual.txt](release-files/Quidcoin-Wallet-0.5-Manual.txt).

* **Prove an address is yours (Sign / verify message).** Sign a short text with your address; anyone can check it with the address and the same text. Use it to show a buyer, a shop or a forum that you own the coins, without moving them. Works with Vault (qd1z) and Fast (qd1r) addresses, with the same quantum-safe signatures as payments. Command: `signmessage` / `verifymessage`.
* **Trade safely with a stranger (Escrow).** The buyer pays into an address that needs 2 of 3 signatures: buyer, seller and a judge both agree on. If the deal goes well, buyer and seller release the coins to the seller. If not, the judge decides together with one of them. Nobody can run away with the coins alone, and the judge never holds them. Commands: `sharedvaultpay`, `sharedvaultsign` (also for any Shared vault).
* **Leave coins to family (Inheritance).** The wallet signs a payment to your heir that the network accepts only from a date you choose, and saves it as a letter file with plain instructions. You keep full control until then; to change the heir, the amount or the date, cancel the letter (the coins come back to you) and make a new one. The heir never needs your keys. Commands: `sendtimelocked`, `canceltimelocked`.
* **Check a certificate or document (Certificate check).** Someone shows you a diploma, contract, invoice or photo and says it was stamped. Choose the file: the wallet searches the whole chain for its fingerprint and shows when it was first stamped. No transaction id needed, the file never leaves your computer, and if one letter was changed it is NOT FOUND. Works for private (salted) stamps with their `.qdcsalt` file. Command: `findstamp`.
* **Ask for an exact amount (Payment request QR).** A shop or a friend enters the amount and a note and shows a QR code (Receive tab); the payer scans it and everything is filled in. Command: `paymentrequest` makes the `quidcoin:` link.

The commands are in Wallet 0.6 and in node 0.6 for Windows, Linux and ARM64 (phone) (`Quidcoin-windows-x64.zip`, `Quidcoin-linux-x86_64.tar.gz`, `Quidcoin-linux-aarch64.tar.gz`). Built with AI assistance. No guarantees.

## Wallet tools (real-life uses)

In the Quidcoin Wallet (Windows): **File > Quidcoin tools...** Step-by-step for all of them: `release-files/Quidcoin-Update-3000-Manual.txt`.

| Tool | Use it for | How |
|---|---|---|
| **Fast or Vault address** | Fast (qd1r) for daily payments, about 6x smaller; Vault (qd1z) for savings, strongest quantum safety | Receive tab > choose Fast or Vault > Create new receiving address (Fast works from block 3000) |
| **Time-locked payment** | Inheritance, a gift for later, a payment that only works after a date | Enter address, amount, "Not before" date > Make and save the payment. After the date, anyone with the file presses "Send a saved payment now" |
| **Timestamp a file** | Proof that a document, photo or contract existed on a date, without publishing it | Choose the file > Write its fingerprint into the chain. Later: same file + transaction id > Check, shows MATCH and the date |
| **Shared vault (2 of 3)** | Family or shop money that needs 2 of 3 people to spend | Each person makes a vault key; paste the 3 public keys > vault address. To spend: person 1 signs, person 2 adds a signature and sends |
| **Text** | A public message or record kept in the chain forever, exactly as written | Write the text > Save this text in the chain. Read: paste a transaction id > Read |
| **Import key file** | Move coins from old key CSV files (pqgetnewkey, PowerShell wallet) into this wallet | Choose the CSV > Find coins > Move them into this wallet |
| **Sign / verify message** | Prove an address is yours without moving coins | Write a text > Sign > Save signature. Others: Load signature > Verify |
| **Escrow** | Safe trade: buyer, seller, judge, any 2 of 3 release the coins | 3 public keys > escrow address > buyer pays. Release or refund: one person starts, a second adds a signature |
| **Inheritance** | Coins go to an heir from a date; you keep control until then | Heir address, amount, date > save the letter. Change your mind: Cancel a letter |
| **Certificate check** | Check when a file was first stamped, without a transaction id | Choose the file (and .qdcsalt for private stamps) > Search the chain |
| **Mining addresses** | Mine each block to a new address of this wallet | Choose how many > Make and save the list > start the node with `-mineaddressfile=<list>` |

Honest notes: text and timestamps cost a fee of 1/3 of the block reward per 10 KB (counted per 100 bytes, so about 0.07 QDC for a timestamp) and are public forever, so never save secrets. A time-locked payment is a signed file: until it is sent, the coins are still yours, and spending them another way cancels it. If 2 of the 3 vault keys are lost, the vault coins are lost. The 2-of-3 vault in the wallet window is new and lightly tested: try small amounts first. Back up your wallet and key files.

## Block 9999 update (hard fork)

In December 2026 several AI systems reviewed the code, and every claim was checked against the code. This update fixes what was real. Coins, keys, addresses, supply, rewards and block size did not change. How to update: `release-files/Quidcoin-Update-9999-Manual.txt`.

New rules from block 9999:

| Change | Why |
|---|---|
| **Long runs of one mining kind count without the other kind's older work**: from the 4th SHA-256 block in a row, and from the 7th RandomX block in a row | A strong miner with only one kind of mining should not be able to undo blocks alone. In our simulation with the new rule, such a miner failed every time, even with 1,000 times the honest speed. |
| **A very late block never makes the next one harder than normal** | After a silence of days, the old formula could count the late block as much harder than it was. |
| **Each kind of mining keeps its own difficulty, however long it was away** | The old search stopped after 20,000 blocks. After that, RandomX would have got the SHA-256 difficulty. |
| **Text in the miner's own reward transaction counts in the 1 MB text limit** (first 1,000 bytes free) | A miner could put up to 2 MB of text in its own block. |

Changes in the node itself (active as soon as you install 0.6):

| Change | Why |
|---|---|
| **Headers must show real work before they are stored** | Stops strangers from filling a node with cheap headers. |
| **No automatic switch, 6 or more blocks deep, to a chain that is weak in one kind of mining** (less than half of our own work there) | It protects updated nodes before block 9999 too. You can still press Switch. |
| **Every block of a rival chain is checked for being late**, not only the first | A chain that was held back is easier to notice. |
| **The Switch choice ends** when the switch is done, or after 24 hours | Before, it could switch the 100-block limit off until a restart. |
| **Stored blocks are checked again after an update** | A node that updates late no longer stays on blocks that the new rules refuse. |
| **Mining with too little memory gives a message** and does not crash | |

More details and the remaining test will be published after block 9999, when everyone has had time to update.

**What this does not solve:** Quidcoin is small. A miner who is far stronger on one kind of mining and also has a real share of the other can still undo recent blocks. For large payments, wait for more than 100 blocks (about 9 hours). More miners of both kinds make this harder.

## Block 5555 update (hard fork)

Everyone who runs a node, a wallet or a miner (RandomX or SHA-256 / Bitaxe) needs version 0.4 or later. An older node can stop following the chain from there. Coins, keys, addresses, supply and reward schedule did not change. How to update, step by step (wallet, PowerShell node, Linux, phone): `release-files/Quidcoin-Update-5555-Manual.txt`.

**Old clearnet nodes:** 0.4 uses Tor by default. If you run a node without Tor and want to keep it that way, add `network=clearnet` to quidcoin.conf before you start 0.4. Nodes that already set `proxy=`, `onlynet=` or `bind=` keep their own settings.

What changed at block 5555, and why:

| Change | Why (facts) |
|---|---|
| **Data fee in 100-byte steps** (same rate: 1/3 of the block reward per 10,000 bytes) | Before, the fee was rounded up to whole 10,000-byte steps. A file fingerprint is about 40 bytes but paid like 10,000 bytes: about 7 QDC. Now it pays about 0.07 QDC. Big texts pay the same as before. |
| **Data fee shared by the next 10 blocks** (1/10 each); the block that includes the data gets none | Before, the whole fee went to the next block. A miner with 30% of the hashrate mines the next block 30% of the time and gets its own fee back. Getting all 10 next blocks with 30% happens 0.0006% of the time (0.3^10), so free data for miners is no longer practical. |
| **Every payment pays a minimum fee by size** (1 satoshi per virtual byte) | Before, a payment could pay no fee at all inside a miner's own block, so a miner could fill blocks with free junk that every node must store forever. A normal 1-input Vault payment now pays under 0.0001 QDC. |
| **Fast → Vault rescue fee is capped** (size part at most 1,000 satoshi) if canary C4 shows ML-DSA is broken | After a break, Fast (qd1r) coins may only move to Vault (qd1z). Fees may jump then, and the cap keeps the rescue cheap for everyone. |
| **One signature per address per payment** | A Vault signature (SLH-DSA-256s, FIPS 205) is 29,792 bytes. Spending 10 coins from one address needed 10 signatures (~298 KB); now it needs 1 (~30 KB), about 90% smaller and cheaper. It is safe because the signature already signs the whole payment, every input included. |
| **At most 3 SHA-256 blocks in a row**, then a RandomX block must come. The limit pauses if no RandomX block came for 2 hours | Bitcoin's SHA-256 network is over 500 EH/s; a Bitaxe does about 1 TH/s. One rented SHA farm can out-mine all Quidcoin SHA miners and take long runs of blocks. With the limit, CPU miners keep a place in every 4 blocks. The 2-hour pause means the chain never stops if CPU mining stops. |

Unchanged: the 100-block reorg limit and the 2-hour emergency difficulty rule.

Node changes in 0.4 (no fork, each node decides for itself):

| Change | Why (facts) |
|---|---|
| **A hidden chain costs more the deeper it reaches**: x2 at 10 blocks deep, x8 at 50 | Attacks that rewrite history (51% and selfish mining) mine a chain in secret and publish it late. Honest chains rarely split more than 1-2 blocks deep, so deep surprises are suspicious. |
| **Late blocks count less**, per mining kind | A block your node first sees more than 2 minutes after its rival chain already had that height was probably held back. |
| **Switch button** when another chain has at least 4x more work for 6 hours | With the 100-block limit, a node that was offline or attacked can stay on the wrong side. The node never switches by itself; you see a warning and press Switch. The 4x / 6 hours limits stop a quick fake chain from tricking you. Command line: `getchainsplit`, `switchchain`. |
| **Tor by default**; choose `network=tor`, `clearnet` or `both` | On clearnet every peer sees your home IP address. Over Tor they see only an .onion address. Clearnet is faster to connect and simpler if you don't need that. |
| **Two seed nodes built in** (Tor), plus [SEEDS.md](SEEDS.md), DNS seeds anyone can add (`adddnsseed=`), and node announcements on the chain (`qdcnode:ADDRESS`) | Before, a new node knew no other node, and users had to copy an address by hand. The seeds are used only to find the first peers; after that a node learns others by itself. |
| **Wallet: File > Network and sharing** (Tor or clearnet, your node link + QR, add a node) | Sharing your node helps others join without any central server. |
| **New commands for people without the wallet app**: `senddata`, `readdata`, `stampfile`, `checkstamp`, `sendtimelocked` | Every wallet tool now also works from PowerShell or a terminal. Examples are in the guide. |

Not changed: supply, reward, block time, signatures, addresses. Lite Vault (smaller SLH-DSA-128s) is not in this update.

## Block 3000 update (hard fork)

Block 3000 has passed. A node older than 0.3 stopped following the chain there. Supply, reward schedule, existing coins and addresses did not change. Step-by-step guide for every new feature: `release-files/Quidcoin-Update-3000-Manual.txt`.

From block 3000:

* **Two kinds of blocks.** RandomX blocks (CPU) and SHA-256d blocks (SHA-256 machines). The kind is marked by version bit 0x100. Each kind has its own LWMA-60 difficulty aiming at one block per 10 minutes, so about one block per 5 minutes overall. Whoever finds a valid block first gets it, same reward. The 2-hour emergency rule works per kind. Chain work counts the geometric mean of both kinds, so neither kind alone can easily rewrite the chain. Honest limit: very large SHA-256 farms can still mine SHA-256d blocks.
* **Fast addresses (qd1r, ML-DSA-65)** beside Vault addresses (qd1z, SLH-DSA). Fast payments are about 6 times smaller. Safety switch: canary C4 is locked with an ML-DSA key; if it is ever spent, every node sees ML-DSA as broken, and from then on Fast coins can only move to Vault addresses. This is an alarm and a stop, not a full rescue, so savings are safer in Vault.
* **Text in the chain** (OP_RETURN data, saved exactly as written): fee is 1/3 of the block reward for each 10,000 bytes (rounded up), paid to the miner of the NEXT block, so miners cannot add their own text for free. Max 1,000,000 bytes per transaction and per block. Block size limit is 2,000,000 bytes.
* **Built-in Stratum server** for SHA-256 miners: `-stratum=3333`. The miner's user name is its payout address.

New in the wallet (0.3): Fast or Vault when making an address; File > Quidcoin tools... with Import key file (moves coins from old key CSV files), Mining addresses list, Time-locked payment, Timestamp a file, Shared vault (2 of 3), and Text.

## Block 1400 update (hard fork)

From block 1400, a new difficulty rule applies: if a block comes 2 hours or more after the previous block, it needs half the difficulty, a quarter after 4 hours, and so on (never below the minimum). This keeps the chain moving if a big miner leaves. In the difficulty average such a block counts as at most 4 times easier, so one late block does not upset the next 60. A block time may be at most 15 minutes ahead of real time, so the 2-hour gap cannot be faked.

Every version published since then includes this rule.

## Connect over Tor

A known node: `vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333`

1. Run Tor (Tor Expert Bundle gives a SOCKS proxy on port 9050; Tor Browser gives one on 9150 while it is open).
2. Start the node through it. Windows example (use 9150 for Tor Browser):

```
C:\Quidcoin\quidcoind.exe -proxy=127.0.0.1:9050 -addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333
```

Linux: `./bin/quidcoind -proxy=127.0.0.1:9050 -addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333`

## Quidcoin Wallet (Windows installer, beta)

Beta. Built with AI assistance. Download `release-files/Quidcoin-Wallet-Setup.exe` (check it against `release-files/Quidcoin-Wallet-Setup-SHA256.txt`) and run it. No admin rights needed.

It installs the Quidcoin wallet window (Send, Receive, Transactions, address book, encryption, backup) with its own Tor. It runs a full node on your PC over Tor only, starts from the two known onion nodes and learns every other Quidcoin node from them. Your wallet stays on your PC in `%APPDATA%\Quidcoin-Wallet`. Back it up (File > Backup Wallet). Nobody can recover lost keys. Short manual: `release-files/Quidcoin-Wallet-Manual.txt`. Installer scripts: `contrib/qt-wallet-installer/`.

![Quidcoin Wallet: Overview](doc/wallet-screenshots/wallet-overview.png)
![Quidcoin Wallet: Send](doc/wallet-screenshots/wallet-send.png)
![Quidcoin Wallet: Receive](doc/wallet-screenshots/wallet-receive.png)

_Screenshots from a test wallet on a private test chain (test addresses start with qdrt1; real ones start with qd1)._

Coins on keys made by the older PowerShell wallet or `pqgetnewkey` (CSV files) can be moved in: File > Quidcoin tools... > Import key file.

New in 0.3.1: **Explorer** button in the top bar. It reads your own node (nothing online): latest blocks with kind (RandomX or SHA-256) and who was paid, both difficulties, network speed, peers, and search by block height, block hash or transaction id. To update, close the wallet and install the new Setup over the old one; your wallet and coins stay.

New in 0.5: four more tools in File > Quidcoin tools (Sign / verify message, Escrow, Inheritance, Certificate check), and the tools open in their own window that you can move and minimise. See [Real-life uses in the wallet](#new-in-wallet-05-real-life-uses).

New in 0.4: **File > Network and sharing**: choose Tor (default, private), Clearnet (faster, shows your IP) or Both; share your node link and QR code; announce your node on the chain; add a friend's node. A chain-split warning with a Switch button. Cheaper Timestamp and Text since block 5555. Close the old wallet (File > Exit) before installing.

![Quidcoin Wallet 0.4: Network and sharing](doc/wallet-screenshots/network-and-sharing.png)

New in 0.3.3: **Timestamp a file** has two kinds. **Public** puts only the file's SHA-256 in the chain. **Private (secret salt)** mixes a random 32-byte secret into it (SHA-256 of salt + file) and saves the secret as `<your file>.qdcsalt` next to the file. Keep that file: without it the stamp cannot be proved. To prove it, show the file and the .qdcsalt file. The node also accepts `-stratum` without `-stratumbind` again (listens on all addresses, 0.0.0.0); the Windows node zip has this fix.

New in 0.3.2: **every wallet is also a seed node.** It gets its own Tor .onion address, and other Quidcoin nodes can connect to it, so the network keeps running even if any one node is off. Your IP stays hidden: the wallet only listens inside your PC, and others reach it through Tor. Start menu > Quidcoin Wallet has two new items: **Copy my node address** (share it with friends if you want; anyone you give it to can link it to you) and **Add a Quidcoin node** (paste a friend's .onion address; it is saved). Older installs switch on by themselves on first start (old settings kept as `quidcoin.conf.before-0.3.2`). To switch the seed part off, change `listenonion=1` to `listenonion=0` in `quidcoin.conf`.

## How to mine

Mining is solo. There are no pools. CPU mining uses RandomX.

1. In Quidcoin Wallet: Receive > Create new receiving address. Copy the `qd1z...` address.
2. Close the wallet. In PowerShell, paste this (put your address in, and how many CPU threads to use):

```
Add-Content "$env:APPDATA\Quidcoin-Wallet\quidcoin.conf" "mine=qd1zYOURADDRESS`r`nminethreads=2"
```

3. Start the wallet again. When you find a block, it shows under Immature. It can be spent after 500 blocks (about 42 hours).

To stop mining, delete those two lines from `quidcoin.conf` (Notepad) and restart the wallet.

Without the wallet window: `quidcoind -mine=qd1zYOURADDRESS -minethreads=2` (plus the Tor options above).

**Bitaxe / SHA-256 miners (from block 3000):** add `stratum=3333` to `quidcoin.conf` and restart. In the Bitaxe settings use your PC's local IP, port 3333, user = your qd1z or qd1r address, password `x`. Allow port 3333 only on your home network; do not open it to the internet. Full guide (Bitaxe, other ASICs, firewall, how to check): `release-files/Quidcoin-SHA256-Mining-Guide.txt`.

## Web wallet

A wallet that runs in the browser: receive, send, sign a message, stamp a file. Keys are made and used only inside the browser. It is new, so use small amounts.

Start your own node 0.6 (or the wallet above), then start the small gateway program: it finds the node and opens the wallet page on your computer. Downloads: `release-files/Quidcoin-Web-Wallet-windows.zip`, `release-files/Quidcoin-Web-Wallet-linux.tar.gz` (x86_64 and ARM64), fingerprints in `release-files/Quidcoin-Web-Wallet-SHA256.txt`. Anyone can also run it for others. Guide, source and what to trust: [web-wallet](web-wallet).

## Windows wallet (older PowerShell version)

Built with AI assistance. Most people should use the wallet installer above. This older one now has node 0.6 inside. A copy downloaded before 1 January 2027 has an old node that stopped at block 5555: back up your key file, close the wallet, then unzip the new download over the old folder. Your key file stays. Download `release-files/Quidcoin-Wallet-windows.zip` (check it against `release-files/Quidcoin-Wallet-SHA256.txt`), unzip, and double-click `Quidcoin Wallet`. It runs its own node over Tor (Tor is downloaded from torproject.org on first start and checked), keeps your keys only on your PC, and has Send, Receive, New address, Import key file and Back up key. Source of the wallet: `wallet/`.

License: MIT.
