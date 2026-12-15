# Quidcoin (QDC)

**Update your wallet to 0.3.3:** new **Private** file timestamps (a secret salt, so short or guessable files such as sealed bids cannot be guessed from the chain). [Download](release-files/Quidcoin-Wallet-Setup.exe)

A peer-to-peer proof-of-work coin, based on Bitcoin Core. Experimental software, built with AI assistance. Not audited. No guarantees.

Whitepaper: [WHITEPAPER.md](WHITEPAPER.md)

* 5-minute blocks; total supply just under 111,000,000 QDC; reward 21.14285714 QDC after a 1,000-block slow start, × 2/3 every 1,750,000 blocks.
* Mining: RandomX (CPU), and from block 3000 also SHA-256d (e.g. Bitaxe). Each has its own difficulty, adjusted every block.
* Post-quantum signatures only: SLH-DSA (NIST FIPS 205, Vault addresses qd1z) and, from block 3000, ML-DSA-65 (FIPS 204, Fast addresses qd1r).
* No premine, no admin keys, no hard-coded seed nodes. Connect with `addnode=<ip>:27333`, or over Tor (below).
* Genesis block: d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7

Files: programs for Windows x64, Linux x86_64 and Linux ARM64, the source code (build it yourself on macOS), and a short manual. Check every download against SHA256SUMS.txt.

The first release's SHA256SUMS.txt (sha256 a85ca45dc5a7101e7c30e3c8c7e0be3b34c227c7f1b3fe9fff692236b1887c25) is recorded in the coinbase of block 81 (369c2bee48456fad80cbe7bd8500e5382684df642d7acd48138e3449b950a02e); an earlier one in block 75. The current SHA256SUMS.txt is newer (block 3000 update).

## Wallet tools (real-life uses)

In Quidcoin Wallet 0.3 (Windows): **File > Quidcoin tools...** Step-by-step for all of them: `release-files/Quidcoin-Update-3000-Manual.txt`.

| Tool | Use it for | How |
|---|---|---|
| **Fast or Vault address** | Fast (qd1r) for daily payments, about 6x smaller; Vault (qd1z) for savings, strongest quantum safety | Receive tab > choose Fast or Vault > Create new receiving address (Fast works from block 3000) |
| **Time-locked payment** | Savings you can't touch early, inheritance, a payment that only works after a date | Enter address, amount, "Not before" date > Make and save the payment. After the date, anyone with the file presses "Send a saved payment now" |
| **Timestamp a file** | Proof that a document, photo or contract existed on a date, without publishing it | Choose the file > Write its fingerprint into the chain. Later: same file + transaction id > Check, shows MATCH and the date |
| **Shared vault (2 of 3)** | Family or shop money that needs 2 of 3 people to spend | Each person makes a vault key; paste the 3 public keys > vault address. To spend: person 1 signs, person 2 adds a signature and sends |
| **Text** | A public message or record kept in the chain forever, exactly as written | Write the text > Save this text in the chain. Read: paste a transaction id > Read |
| **Import key file** | Move coins from old key CSV files (pqgetnewkey, PowerShell wallet) into this wallet | Choose the CSV > Find coins > Move them into this wallet |
| **Mining addresses** | Mine each block to a new address of this wallet | Choose how many > Make and save the list > start the node with `-mineaddressfile=<list>` |

Honest notes: text and timestamps cost a fee of 1/3 of the block reward per 10 KB (about 7 QDC today) and are public forever, so never save secrets. A time-locked payment is a signed file: until it is sent, the coins are still yours, and spending them another way cancels it. If 2 of the 3 vault keys are lost, the vault coins are lost. The 2-of-3 vault in the wallet window is new and lightly tested: try small amounts first. Back up your wallet and key files.

## Update before block 3000 (hard fork)

Every node and wallet must run the new version (0.3) before block 3000. An old node stops following the chain at block 3000. Supply, reward schedule, existing coins and addresses do not change. Step-by-step guide for every new feature: `release-files/Quidcoin-Update-3000-Manual.txt`.

From block 3000:

* **Two kinds of blocks.** RandomX blocks (CPU) and SHA-256d blocks (SHA-256 miners such as a Bitaxe). The kind is marked by version bit 0x100. Each kind has its own LWMA-60 difficulty aiming at one block per 10 minutes, so about one block per 5 minutes overall. Whoever finds a valid block first gets it, same reward. The 2-hour emergency rule works per kind. Chain work counts the geometric mean of both kinds, so neither kind alone can easily rewrite the chain. Honest limit: very large SHA-256 farms can still mine SHA-256d blocks.
* **Fast addresses (qd1r, ML-DSA-65)** beside Vault addresses (qd1z, SLH-DSA). Fast payments are about 6 times smaller. Safety switch: canary C4 is locked with an ML-DSA key; if it is ever spent, every node sees ML-DSA as broken, and from then on Fast coins can only move to Vault addresses. This is an alarm and a stop, not a full rescue: keep savings in Vault.
* **Text in the chain** (OP_RETURN data, saved exactly as written): fee is 1/3 of the block reward for each 10,000 bytes (rounded up), paid to the miner of the NEXT block, so miners cannot add their own text for free. Max 1,000,000 bytes per transaction and per block. Block size limit is 2,000,000 bytes.
* **Built-in Stratum server** for SHA-256 miners: `-stratum=3333`. The miner's user name is its payout address.

New in the wallet (0.3): Fast or Vault when making an address; File > Quidcoin tools... with Import key file (moves coins from old key CSV files), Mining addresses list, Time-locked payment, Timestamp a file, Shared vault (2 of 3), and Text.

## Update before block 1400 (hard fork)

From block 1400, a new difficulty rule applies: if a block comes 2 hours or more after the previous block, it needs half the difficulty, a quarter after 4 hours, and so on (never below the minimum). This keeps the chain moving if a big miner leaves. In the difficulty average such a block counts as at most 4 times easier, so one late block does not upset the next 60. A block time may be at most 15 minutes ahead of real time, so the 2-hour gap cannot be faked.

Every node must run the new version before block 1400: stop your node, replace `quidcoind` and `quidcoin-cli` with the new ones (the wallet zip is updated too), start it again. Your data and keys stay. An old node keeps working until a 2-hour gap happens; then it stops following the chain until you update it.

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

## Windows wallet (older PowerShell version)

Built with AI assistance. Download `release-files/Quidcoin-Wallet-windows.zip` (check it against `release-files/Quidcoin-Wallet-SHA256.txt`), unzip, and double-click `Quidcoin Wallet`. It runs its own node over Tor (Tor is downloaded from torproject.org on first start and checked), keeps your keys only on your PC, and has Send, Receive, New address, Import key file and Back up key. Source of the wallet: `wallet/`.

License: MIT.
