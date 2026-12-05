# Quidcoin (QDC)

Under development. A peer-to-peer proof-of-work coin, based on Bitcoin Core. Experimental software, built with AI assistance. Not audited. No guarantees.

* 5-minute blocks; total supply just under 111,000,000 QDC; reward 21.14285714 QDC after a 1,000-block slow start, × 2/3 every 1,750,000 blocks.
* RandomX mining (CPU). Difficulty starts at the minimum and adjusts every block.
* Post-quantum signatures only (SLH-DSA, NIST FIPS 205).
* No premine, no admin keys, no seed nodes. Connect with `addnode=<ip>:27333`.
* Genesis block: d350adfc44d3cc5fb0279f41a798d7d1cf88165c440d15c3ae734a3f90bc75b7

Files: programs for Windows x64, Linux x86_64 and Linux ARM64, the source code (build it yourself on macOS), and a short manual. Check every download against SHA256SUMS.txt.

SHA256 of SHA256SUMS.txt (84914f62b161aa8f425242ebe2fc9bbd9297a15967efbd1f3722f5715225a801) is recorded in the coinbase of block 75 (b5ec1c95c0d5fc44d614884439a86a87eeb8c648581b6bada653435da41442e4).

License: MIT.
