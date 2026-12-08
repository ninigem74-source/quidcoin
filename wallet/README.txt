QUIDCOIN WALLET for Windows
Under development. Built with AI assistance. Experimental: no guarantees, coins may have no value.

START: double-click "Quidcoin Wallet.cmd".
  If Windows says "Windows protected your PC": click "More info", then "Run anyway".
  The very first start downloads the official Tor from torproject.org (about 15 MB) and checks its fingerprint.
  The first start downloads and checks the Quidcoin chain over Tor. Wait until it says "Up to date".
  Your address appears in the window. Give it to people who pay you.

YOUR KEY: the file MY-WALLET-KEY.csv in this folder. It is created on first start.
  Use the "Back up key..." button (Receive tab; "New address" makes more addresses) to save a copy on a USB stick. Never send MY-WALLET-KEY.csv to anyone.
  If you lose it, your coins are gone for good. Nobody can recover them.

CLOSE: close the window. It stops the node and Tor by itself (takes a few seconds).

Send is greyed out until the wallet is up to date and connected.
Payments cannot be undone. Fee: about 0.0002 QDC per coin used.

PORTS used (so it never clashes with another Quidcoin node, Tor Browser or Bitcoin): Tor 9350, node 27391, control 27395.
The wallet connects over Tor to the node in wallet.conf, then downloads and checks every block itself.
