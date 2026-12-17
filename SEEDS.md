# Quidcoin seed nodes

New nodes need a first node to talk to. After that they learn every other node by themselves.

Built into the program (used only when a node knows no other peers yet):

    vddqmnh7frpxz54mscd5botbrqnuwhmz7ftjnwlw3hnxflfsuo2xfoad.onion:27333
    fwmuaeyd7drae7rahjnphlj55ou67ztzezgsxtbgok2mnvgmyzmt7qid.onion:27333

Community nodes (add with `addnode=ADDRESS` in quidcoin.conf):

    (none yet)

Want your node listed? Keep it running for about 30 days, then ask in the BitcoinTalk topic.
Listed nodes that stay reachable may be built into the next release.

Other ways to find nodes, with nobody in charge:
- every node and wallet is itself a seed for others (Tor by default; clearnet if you choose it);
- node announcements on the chain: `senddata "qdcnode:YOUR.onion:27333"` (pays the small data fee);
- DNS seeds that anyone may run: `adddnsseed=HOSTNAME`.
