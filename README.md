# Quidcoin (QDC)

Under development. A peer-to-peer proof-of-work coin, based on Bitcoin Core. Experimental software, built with AI assistance. Not audited. No guarantees.

* 5-minute blocks; total supply just under 111,000,000 QDC; reward 21.14285714 QDC after a 1,000-block slow start, × 2/3 every 1,750,000 blocks.
* RandomX mining (CPU). Difficulty starts at the minimum and adjusts every block.
* Post-quantum signatures only (SLH-DSA, NIST FIPS 205).
* No premine, no admin keys, no hard-coded seed nodes. Connect with `addnode=<ip>:27333`, or over Tor (below).
* Genesis block: d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7

Files: programs for Windows x64, Linux x86_64 and Linux ARM64, the source code (build it yourself on macOS), and a short manual. Check every download against SHA256SUMS.txt.

The first release's SHA256SUMS.txt (sha256 a85ca45dc5a7101e7c30e3c8c7e0be3b34c227c7f1b3fe9fff692236b1887c25) is recorded in the coinbase of block 81 (369c2bee48456fad80cbe7bd8500e5382684df642d7acd48138e3449b950a02e); an earlier one in block 75. The current SHA256SUMS.txt is newer (block 1400 update).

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

Beta. Under development. Built with AI assistance. Download `release-files/Quidcoin-Wallet-Setup.exe` (check it against `release-files/Quidcoin-Wallet-Setup-SHA256.txt`) and run it. No admin rights needed.

It installs the Quidcoin wallet window (Send, Receive, Transactions, address book, encryption, backup) with its own Tor. It runs a full node on your PC over Tor only, starts from the two known onion nodes and learns every other Quidcoin node from them. Your wallet stays on your PC in `%APPDATA%\Quidcoin-Wallet`. Back it up (File > Backup Wallet). Nobody can recover lost keys. Short manual: `release-files/Quidcoin-Wallet-Manual.txt`. Installer scripts: `contrib/qt-wallet-installer/`.

Keys made by the older PowerShell wallet or `pqgetnewkey` can't be imported into it yet. Send those coins to an address from the new wallet.

## How to mine

Mining is solo and uses your CPU (RandomX). There are no pools.

1. In Quidcoin Wallet: Receive > Create new receiving address. Copy the `qd1z...` address.
2. Close the wallet. In PowerShell, paste this (put your address in, and how many CPU threads to use):

```
Add-Content "$env:APPDATA\Quidcoin-Wallet\quidcoin.conf" "mine=qd1zYOURADDRESS`r`nminethreads=2"
```

3. Start the wallet again. When you find a block, it shows under Immature. It can be spent after 500 blocks (about 42 hours).

To stop mining, delete those two lines from `quidcoin.conf` (Notepad) and restart the wallet.

Without the wallet window: `quidcoind -mine=qd1zYOURADDRESS -minethreads=2` (plus the Tor options above).

## Windows wallet (older PowerShell version)

Under development. Built with AI assistance. Download `release-files/Quidcoin-Wallet-windows.zip` (check it against `release-files/Quidcoin-Wallet-SHA256.txt`), unzip, and double-click `Quidcoin Wallet`. It runs its own node over Tor (Tor is downloaded from torproject.org on first start and checked), keeps your keys only on your PC, and has Send, Receive, New address, Import key file and Back up key. Source of the wallet: `wallet/`.

License: MIT.
