# Quidcoin web wallet (test version)

A wallet that runs in the browser: receive, send, sign a message, stamp a file. Keys are made and used only inside the browser. Use small amounts while it is a test version.

Two parts:

* **The page** (`gateway/wallet.html`, one file). Makes the keys, checks every coin, signs.
* **The gateway** (one program). Runs next to a Quidcoin node, serves the page and gives it three things: the coins of an address, where a fingerprint was stamped, and a way to send a signed payment. It never gets a key.

## Use it with your own node

1. Start your node (or open the Quidcoin Wallet app).
2. Start `Quidcoin-Web-Wallet`. It finds the node by itself and opens `http://127.0.0.1:27390`. With two nodes on one computer it takes the one that knows the most blocks; its window shows which.

Use node 0.6 or later: from block 9999 an older node can stop following the chain, and then the wallet shows wrong balances.

If your node's data is in an unusual folder: `Quidcoin-Web-Wallet -datadir=D:\mydata`

The node must keep all blocks (no `prune=`).

## Run it for others

Run your node and the gateway on a server, and put a web server with https (or a Tor onion service) in front of port 27390:

    ./quidcoin-gateway -nobrowser -datadir=/home/me/.quidcoin

    # torrc
    HiddenServiceDir /var/lib/tor/quidcoin-wallet
    HiddenServicePort 80 127.0.0.1:27390

Never open the node's own command port (27332) to others. You are responsible for the service you run.

The server in front must set `X-Forwarded-For`. Then the gateway limits each visitor (200 requests at once, then 2 a second) and visitors can't block your own use. Without that header (for example behind Tor) nobody is limited one by one.

The page can also come from another site than the gateway, for example a static one. Put `wallet.html` there and next to it a file `gateway.json` with the gateways to try, in order:

    {"gateways": ["https://gateway.example.org"]}

## What to trust

* The gateway sees which addresses you ask about, and your IP address unless you use Tor. Your own node is the most private.
* A dishonest gateway can hide coins or payments. It cannot take coins: the page checks each coin against the transaction that made it before signing.
* Whoever serves the **page** could serve a changed one that steals keys. If you do not know the operator, save `wallet.html` from the source code, open it from your own disk and set the operator's address under Settings > Gateway.
* The saved wallet is locked with your password (scrypt, XChaCha20-Poly1305). Your 24 words are the only backup.

## Technical

* Signatures: the node's own C code (`src/slhdsa`, `src/mldsa`) compiled to WebAssembly.
* Addresses: BIP39 words, then BIP32 `m/84'/0'/0'/0/i` for Fast and `m/86'/0'/0'/0/i` for Vault, then the same steps as the desktop wallet's `mq()` and `pq()`.
* The page knows the rules before and after block 5555 (data fee, one signature per address). The block 9999 update changes only mining rules, so payments stay the same.
* The gateway keeps its list of coins in memory and reads the chain again at each start.

API: `GET /api/info`, `POST /api/coins {"addresses":[]}`, `POST /api/prevtx {"txids":[]}`, `POST /api/send {"hex":""}`, `GET /api/stamp/<fingerprint>`.

## Build and test

Needs clang, lld, Node.js 22 and Go 1.22 or newer.

    sh crypto/build.sh && npm ci && node build.mjs
    cd gateway && go build -trimpath -ldflags "-s -w" -o quidcoin-gateway .
    go test . && cd ..
    node --test test/unit.test.mjs
    node test/e2e.mjs <folder with quidcoind> gateway/quidcoin-gateway

Experimental, built with AI assistance. No guarantees.
