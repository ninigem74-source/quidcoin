# How to run Quidcoin yourself

*This is the longer guide, with links. The short one is text 6 of 8 in the Quidcoin chain. It has no links, so it still works if every website is gone. All the texts are in [chain-texts](chain-texts).*

Quidcoin has no company and no admin key. The chain runs as long as some people run nodes and some people mine. They are all helpers, and no helper has special power over the rules. This page lists what everyone needs to know to do the same jobs. You don't need permission for any of it.

Some things still depend on one helper: the GitHub account, the BitcoinTalk topic, the first public explorer, and the two seed nodes built into the program. The more people run their own, the less that matters.

No guarantees and no promise of value. Built with AI assistance. Not audited.

| Job | What happens if nobody does it |
|---|---|
| [Run a node](#1-run-a-node) | There is no network |
| [Be a seed](#2-be-a-seed) | New people can't find the network |
| [Mine](#3-mine) | No new blocks, so no payment confirms |
| [Run an explorer](#4-run-an-explorer) | People can only look things up in their own wallet or node |
| [Keep copies of the code](#5-keep-copies-of-the-code) | One deleted account could take the downloads away |
| [Build and check releases](#6-build-and-check-releases) | Bugs stay unfixed |

## 1. Run a node

**Windows, easiest:** install [Quidcoin-Wallet-Setup.exe](release-files/Quidcoin-Wallet-Setup.exe). The wallet is a full node with its own Tor.

**Linux or ARM64:** unpack `Quidcoin-linux-x86_64.tar.gz` or `Quidcoin-linux-aarch64.tar.gz` from [release-files](release-files), start Tor, then:

    ./bin/quidcoind

Check that it works. The block number should match an explorer or another node:

    ./bin/quidcoin-cli getblockcount
    ./bin/quidcoin-cli getconnectioncount

The node uses Tor by default. To use the normal internet, add `network=clearnet` or `network=both` to `quidcoin.conf`. Other nodes can then see your IP address.

**If the node finds no peers.** Two seed nodes are built into the program. Both are run by one helper, and they may go offline. If they do, add any node you know to `quidcoin.conf` and restart:

    addnode=ADDRESS:27333

Look for addresses in [SEEDS.md](SEEDS.md), on the Nodes page of an explorer, or in the [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0). One working address is enough. Your node learns the others from it.

## 2. Be a seed

A seed is an ordinary node that stays online and that other nodes can reach. Nobody approves seeds.

1. **Let others reach your node.**
   - *Windows wallet:* nothing to do. It has its own onion address.
   - *Linux with Tor:* add these lines to `/etc/tor/torrc`, restart Tor, then restart the node. The user running the node must be allowed to read Tor's cookie file ([doc/tor.md](doc/tor.md) explains how).

         ControlPort 9051
         CookieAuthentication 1
         CookieAuthFileGroupReadable 1

   - *Clearnet:* open port 27333 on your router or server.
2. **Find your address.** Run `quidcoin-cli getnetworkinfo` and look under `localaddresses`.
3. **Announce it on the chain.** In the wallet: **File > Network and sharing > Announce**. From the command line, with a wallet that holds a few coins:

       quidcoin-cli senddata "qdcnode:YOUR_ADDRESS:27333"

   This costs about 0.07 QDC.
4. **Repeat about every 3 weeks.** Nodes ignore announcements older than 30 days.

A brand-new node can't read announcements until it has downloaded the chain, so it still needs one first address. Please also post yours in places people can find without a node, such as a forum or a website.

Don't turn on pruning on a seed. New nodes need the old blocks from someone. You can also run a DNS seed; others use it with `adddnsseed=HOSTNAME`.

## 3. Mine

Mining is solo, and the miner is part of the node.

- **CPU (RandomX):** start the node with `-mine=YOUR_ADDRESS -minethreads=2`
- **SHA-256 machines:** see the [SHA-256 mining guide](release-files/Quidcoin-SHA256-Mining-Guide.txt)
- **Windows wallet:** see [How to mine](README.md#how-to-mine)

At most 3 SHA-256 blocks can come in a row, so the chain needs CPU miners too. If one kind of miner leaves, its difficulty halves after 2 hours without a block of that kind, and again every 2 hours. If CPU miners are gone for 2 hours, SHA-256 blocks may continue alone.

A small chain is easier to attack than a big one. Someone with more mining power than everyone else can reverse recent blocks. How long to wait is your choice: an unconfirmed payment can be taken back, 6 confirmations are safer for small payments, and 60 for large ones.

## 4. Run an explorer

The explorer reads your own node. The code and setup steps are at [quidcoin-explorer](https://github.com/ninigem74-source/quidcoin-explorer).

- **For yourself:** run `explorer.ps1` (Windows) or `explorer.py` (Linux, phone) and open http://127.0.0.1:27380
- **For everyone, over Tor:** add an onion address for it, as shown in that README.
- **For everyone, on the web:** make your own GitHub repository and use `-Mirror -Repo YOU/YOUR-REPO`. Copy the `site/` folders too, so that the stamp, draw and other tools also have a second home.

The first public explorer is updated from one computer. If that computer stops, the page stays up but shows no new blocks. Check the time of its latest block before you rely on it.

## 5. Keep copies of the code

The code is under the MIT licence. You may copy, change and publish it.

Make a full copy of both repositories, and run the update line now and then:

    git clone --mirror https://github.com/ninigem74-source/quidcoin.git
    git clone --mirror https://github.com/ninigem74-source/quidcoin-explorer.git
    git -C quidcoin.git remote update

Put a copy somewhere other than GitHub as well. The repository includes the program files, so a copy keeps the downloads too.

## 6. Build and check releases

**Check a download.** Compare its SHA-256 with [SHA256SUMS.txt](release-files/SHA256SUMS.txt):

    sha256sum FILE            (Linux)
    Get-FileHash FILE         (Windows PowerShell)

A match shows that the file is the one the publisher listed. It doesn't show that the publisher is honest. For that, read the code and build it yourself.

**Check that you have the original.** The original version is recorded in the Quidcoin chain itself. "Text 8: verify it yourself" holds the SHA-256 fingerprints of the files. The [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0) names its transaction. You can open it in any explorer. To let your own node do the comparing, put `txindex=1` in `quidcoin.conf`, open the folder with your downloads and `SHA256SUMS.txt`, and put the transaction id in the first line.

Windows PowerShell (`quidcoin-cli` must be found, so use its full path if needed):

    $TXID = "THE_TRANSACTION_ID"
    $t = (quidcoin-cli readdata $TXID | ConvertFrom-Json).text
    if ($t.Contains((Get-FileHash SHA256SUMS.txt).Hash.ToLower())) { $t += Get-Content SHA256SUMS.txt -Raw }
    Get-ChildItem -File | ForEach-Object { $h = (Get-FileHash $_.FullName).Hash.ToLower(); if ($t.Contains($h)) { "ORIGINAL   " + $_.Name } else { "DIFFERENT  " + $_.Name } }

Linux:

    TXID=THE_TRANSACTION_ID
    t=$(quidcoin-cli readdata $TXID)
    case "$t" in *$(sha256sum < SHA256SUMS.txt | cut -c1-64)*) t="$t $(cat SHA256SUMS.txt)";; esac
    for f in *; do h=$(sha256sum < "$f" | cut -c1-64); case "$t" in *$h*) echo "ORIGINAL   $f";; *) echo "DIFFERENT  $f";; esac; done

ORIGINAL means that nobody has changed the file. DIFFERENT means that it is another version or a changed file. An honest new version, from the same helper or from someone else, also shows DIFFERENT.

**Get a text back from the chain.** The eight texts, including the whitepaper, are stored in the chain in full, so they survive even if every website is gone. Text 8 gives the transaction ids. To save one as a file:

    quidcoin-cli readdata TXID | python3 -c "import json,sys; sys.stdout.buffer.write(bytes.fromhex(json.load(sys.stdin)[0]['hex']))" > FILE

In Windows PowerShell:

    $h = (quidcoin-cli readdata TXID | ConvertFrom-Json).hex
    [IO.File]::WriteAllBytes("$PWD\FILE", [byte[]]@(for ($i = 0; $i -lt $h.Length; $i += 2) { [Convert]::ToByte($h.Substring($i, 2), 16) }))

The programs and the source code are too big for this. The chain holds only their fingerprints, so please keep copies.

**Build on Ubuntu 24.04 or similar:**

    sudo apt install build-essential cmake python3 libboost-dev libsqlite3-dev
    git clone https://github.com/ninigem74-source/quidcoin.git
    cd quidcoin
    cmake -B build -DENABLE_IPC=OFF -DBUILD_TESTS=OFF
    cmake --build build -j4

The programs are in `build/bin`. For Windows files, see [doc/build-windows.md](doc/build-windows.md); the installer scripts are in `contrib/qt-wallet-installer`. Your files won't have the same SHA-256 as the published ones, because the builds aren't reproducible yet.

**If you publish your own release:**

1. Build from a clean folder, or add `--clean-first`. A leftover file from an older build once produced a Quidcoin wallet that crashed on start.
2. Test it on a private test chain first (`-regtest`), then on one real computer.
3. Publish the source, the program files and a `SHA256SUMS.txt` together.
4. Sign the SHA-256 of `SHA256SUMS.txt` with a Quidcoin address (`signmessage`), and use the same address every time. People can then see that each release comes from the same person.
5. Record the date: `quidcoin-cli stampfile /full/path/SHA256SUMS.txt`
6. Say what changed and why. Use your own name for the release, so that nobody mistakes it for the original.

Nobody who helps you ever needs your wallet file, private key, password or access token. Whoever has them can take your coins.

## 7. If the rules ever need to change

Most updates don't touch the rules, and each person can install them whenever they like. A **hard fork** changes the rules. Every node, wallet, miner and explorer must then update before a chosen block, or it stops following the new chain.

Quidcoin did this at blocks 1400, 3000, 5555 and 9999. They came quickly because the chain was very young, and the last one because it fixes mistakes. Each person chooses which program to run. A slower way is safer:

1. **Publish the idea first**, with the reason, the exact rule and the risks. Leave time for people to disagree.
2. **Write the code.** Fork heights are in `src/kernel/chainparams.cpp`. Search the code for `nQuid9999Height` to see how the last change was done.
3. **Test it** on `-regtest`. The options `-test=fork`, `-test=fork4444` and `-test=fork9999` switch the earlier rules on at low blocks, and a new fork can copy that. The Quidcoin tests are in [test/quidcoin](test/quidcoin).
4. **Choose a block far ahead.** There are about 288 blocks a day, so 90 days is about 26,000 blocks.
5. **Publish code and program files early**, and ask miners, node runners and explorer owners to confirm that they have updated.
6. **Go ahead only if most of them have.** Otherwise move the block further out.

Nobody can force a fork. If only some people update, the chain splits in two and both sides carry on. Nodes don't cross over to a chain that split more than 100 blocks ago. `quidcoin-cli getchainsplit` shows whether your node sees another chain with more work.

The [whitepaper](WHITEPAPER.md) lists what should stay fixed: the 111,000,000 supply cap, the reward schedule, no premine and no special rewards. Anyone may choose different ones, but that makes a different coin. Its own name, network magic, port, address prefix and first block keep people from mixing the two up.

**Block size.** The limit is 2 MB. A limit that grows and shrinks with use has been [discussed](https://bitcointalk.org/index.php?topic=5603325.0), but it isn't in the code.

## Where to find things

| What | Where |
|---|---|
| Rules of the chain | [WHITEPAPER.md](WHITEPAPER.md) |
| Wallet tools, step by step | [Wallet tools manual](release-files/Quidcoin-Wallet-0.5-Manual.txt) (written for 0.5, the same in 0.6) |
| Node commands and network settings | [Block 5555 manual](release-files/Quidcoin-Update-5555-Manual.txt) |
| Using a node from your own program | [PROGRAMS-AND-AI.md](PROGRAMS-AND-AI.md) |
| Ideas for things to build | [COMMUNITY-TOOLS.md](COMMUNITY-TOOLS.md) |
| Report a bug, serious or small | [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0). For a serious one, read [SECURITY.md](SECURITY.md) first. Anyone who joins can help fix it. |
| Talk to others | [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0) |
