# Quidcoin (QDC)

Under development. A peer-to-peer proof-of-work coin, based on Bitcoin Core. Experimental software, built with AI assistance. Not audited. No guarantees.

* 5-minute blocks; total supply just under 111,000,000 QDC; reward 21.14285714 QDC after a 1,000-block slow start, × 2/3 every 1,750,000 blocks.
* RandomX mining (CPU). Difficulty starts at the minimum and adjusts every block.
* Post-quantum signatures only (SLH-DSA, NIST FIPS 205).
* No premine, no admin keys, no hard-coded seed nodes. Connect with `addnode=<ip>:27333`, or over Tor (below).
* Genesis block: d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7

Files: programs for Windows x64, Linux x86_64 and Linux ARM64, the source code (build it yourself on macOS), and a short manual. Check every download against SHA256SUMS.txt.

SHA256 of SHA256SUMS.txt (a85ca45dc5a7101e7c30e3c8c7e0be3b34c227c7f1b3fe9fff692236b1887c25) is recorded in the coinbase of block 81 (369c2bee48456fad80cbe7bd8500e5382684df642d7acd48138e3449b950a02e). An earlier version's SHA256SUMS.txt was recorded in block 75.

## Connect over Tor

A known node: `vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333`

1. Run Tor (Tor Expert Bundle gives a SOCKS proxy on port 9050; Tor Browser gives one on 9150 while it is open).
2. Start the node through it. Windows example (use 9150 for Tor Browser):

```
C:\Quidcoin\quidcoind.exe -proxy=127.0.0.1:9050 -addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333
```

Linux: `./bin/quidcoind -proxy=127.0.0.1:9050 -addnode=vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333`

## Windows wallet

Under development. Built with AI assistance. Download `release-files/Quidcoin-Wallet-windows.zip` (check it against `release-files/Quidcoin-Wallet-SHA256.txt`), unzip, and double-click `Quidcoin Wallet`. It runs its own node over Tor (Tor is downloaded from torproject.org on first start and checked), keeps your keys only on your PC, and has Send, Receive, New address, Import key file and Back up key. Source of the wallet: `wallet/`.

License: MIT.
