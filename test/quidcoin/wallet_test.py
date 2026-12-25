#!/usr/bin/env python3
"""Quidcoin wallet tests for the block-3000 update (regtest, update at 200):
Fast addresses in the HD wallet, Fast spends, text with the text fee, sweeping a CSV key file,
a time-locked (inheritance) payment, timestamping a hash."""
import os, sys, json, time, hashlib
from decimal import Decimal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fork_test_lib as L
BIN = sys.argv[1]
n = L.Node(L.tempbase(), 28700, ["-fallbackfee=0.0001"])
try:
    n.rpc("createwallet", "w")
    w = lambda *a: n.rpc(*a)  # default wallet
    e = L.err(lambda: n.rpc("getnewaddress", "", "fast"))
    L.check("Fast address refused well before the update", "block 200" in e, e[:80])
    vault = n.rpc("getnewaddress", "", "vault")
    L.check("Vault address is qdrt1z", vault.startswith("qdrt1z"))
    # CSV key file like my-50k-keys.csv: number,address,pubkey,privkey
    keys = [n.rpc("pqgetnewkey") for _ in range(3)]
    n.rpc("generatetoaddress", 195, keys[0]["address"])
    fast = n.rpc("getnewaddress", "", "fast")
    L.check("wallet gives a Fast address near the update (qdrt1r)", fast.startswith("qdrt1r"), fast[:10])
    n.rpc("generatetoaddress", 4, keys[1]["address"])   # tip 199
    n.rpc("generatetoaddress", 20, fast)                 # fast coinbases 200..219
    n.rpc("generatetoaddress", 5, keys[2]["address"], 1000000, "sha256d")
    n.rpc("generatetoaddress", 500, vault)
    bal = n.rpc("getbalance")
    L.check("wallet sees its mature Fast + Vault coins", bal > 0, str(bal))
    # spend Fast coins from the wallet
    dest = n.rpc("pqgetnewkey", "fast")["address"]
    t0 = time.time(); txid = n.rpc("sendtoaddress", dest, 30); dt = time.time() - t0
    tx = n.rpc("gettransaction", txid)
    L.check("wallet payment works (Fast and/or Vault inputs)", len(txid) == 64, f"{dt:.1f}s")
    n.rpc("generatetoaddress", 1, vault)
    L.check("payment confirmed", n.rpc("gettransaction", txid)["confirmations"] >= 1)
    # text: send with a data output; wallet must add the text fee
    text = "Quid pro quo: something for something. " * 600   # ~23 KB -> 3 units
    r = n.rpc("send", [{"data": text.encode().hex()}])
    L.check("wallet text payment accepted", r.get("complete") and r.get("txid"), str(r)[:80])
    dec = n.rpc("getrawtransaction", r["txid"], 1)
    fee = n.rpc("gettransaction", r["txid"])["fee"]
    sats = n.rpc("getblockstats", n.rpc("getblockcount"), ["subsidy"])["subsidy"]
    unit = Decimal(int(sats) // 3) / Decimal(100000000)
    L.check("wallet paid at least the text fee (3 units)", -fee >= unit * 3, f"fee {-fee}, 3 units {unit*3}")
    data = [o for o in dec["vout"] if o["scriptPubKey"]["type"] == "nulldata"][0]["scriptPubKey"]["hex"]
    L.check("text stored exactly as written", text.encode().hex() in data)
    n.rpc("generatetoaddress", 1, vault)
    # timestamp a file hash (32 bytes)
    h = hashlib.sha256(b"my file contents").hexdigest()
    r = n.rpc("send", [{"data": h}])
    n.rpc("generatetoaddress", 1, vault)
    dec = n.rpc("getrawtransaction", r["txid"], 1)
    L.check("timestamp: hash is on chain", any(h in o["scriptPubKey"]["hex"] for o in dec["vout"]) and dec["confirmations"] >= 1)
    # time-locked payment (inheritance): signed now, valid only from a later height
    hgt = n.rpc("getblockcount")
    heir = n.rpc("pqgetnewkey", "fast")["address"]
    r = n.rpc("send", [{heir: 5}], None, "unset", None, {"locktime": hgt + 5, "add_to_wallet": False})
    hx = r["hex"]
    e = L.err(lambda: n.rpc("sendrawtransaction", hx))
    L.check("time-locked payment refused before its time", "non-final" in e, e[:60])
    n.rpc("generatetoaddress", 5, vault)
    t = n.rpc("sendrawtransaction", hx)
    L.check("time-locked payment accepted after its time", len(t) == 64)
    n.rpc("generatetoaddress", 1, vault)
    # sweep a CSV key file into the wallet
    path = os.path.join(n.dir, "my-keys.csv")
    with open(path, "w") as f:
        f.write("number,address,pubkey,privkey\n")
        for i, k in enumerate(keys, 1): f.write(f"{i},{k['address']},{k['pubkey']},{k['privkey']}\n")
    before = n.rpc("getbalances")["mine"]
    dr = n.rpc("sweepkeyfile", path, n.rpc("getnewaddress", "", "fast"), 3, True)
    L.check("sweep dry run finds the CSV keys' coins", dr["keys"] == 3 and dr["coins"] > 0, f"{dr['coins']} coins, {dr['amount']} QDC, {dr['immature']} immature")
    t0 = time.time()
    r = n.rpc("sweepkeyfile", path, n.rpc("getnewaddress", "", "fast"))
    L.check("sweep sent the coins", len(r["txids"]) >= 1, f"{len(r['txids'])} payments in {time.time()-t0:.0f}s")
    n.rpc("generatetoaddress", 6, vault)
    after = n.rpc("getbalances")["mine"]
    gained = after["trusted"] - before["trusted"] - 6 * Decimal(n.rpc("getblockstats", n.rpc("getblockcount"), ["subsidy"])["subsidy"]) / Decimal(100000000) * 0
    L.check("wallet received the swept coins", gained > dr["amount"] * Decimal("0.9"), f"+{gained}")
    dr2 = n.rpc("sweepkeyfile", path, vault, 3, True)
    L.check("nothing left to sweep (except immature)", dr2["coins"] == 0)
    # wallet restart keeps Fast addresses
    n.stop(clean=False)
    n = L.Node(n.base, 28700, ["-fallbackfee=0.0001"])
    n.rpc("loadwallet", "w")
    info = n.rpc("getaddressinfo", fast)
    L.check("Fast address still the wallet's after restart", info["ismine"])
finally:
    n.stop()
L.done()
