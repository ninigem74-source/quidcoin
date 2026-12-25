# Quidcoin seed nodes

A new node needs one address to start from. After that it learns the other nodes by itself.

## Be a seed

Anyone can be a seed. You don't need permission, and there is no waiting time.

Keep a node online that others can reach, then announce it on the chain:

- **Wallet:** File > Network and sharing > Announce
- **Command line:** `quidcoin-cli senddata "qdcnode:YOUR_ADDRESS:27333"`

Announce again about every 3 weeks, because nodes ignore announcements older than 30 days. Section 2 of [RUN-QUIDCOIN.md](RUN-QUIDCOIN.md) has the full steps.

A clearnet announcement publishes your IP address for good. Use an onion address if you don't want that.

## Find a node

- **Built into the program** (used only when a node knows no others yet). One helper runs both, and they may go offline without notice:

      vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333
      fwmuaeyd7drae7rahjnphlj55ou67ztzezgsxtbgok2mnvgmyzmt7qid.onion:27333

- **Announced on the chain:** the [Nodes page](https://ninigem74-source.github.io/quidcoin-explorer/nodes.html) of an explorer lists them.
- **From other people:** ask in the [BitcoinTalk topic](https://bitcointalk.org/index.php?topic=5602219.0).

To use an address, add `addnode=ADDRESS:27333` to `quidcoin.conf` and restart the node.

Nobody checks these addresses, and any of them may be offline. A bad node can't steal your coins or change the rules, because your own node checks every block. To be safer, connect to several nodes run by different people.

DNS seeds also work, and anyone may run one: `adddnsseed=HOSTNAME`.
