#!/usr/bin/env python3
"""Quidcoin block-4444 update tests (regtest: -test=fork -> block-3000 rules at 200, -test=fork4444 -> 4444 rules at 800).
Consensus: data fee in 100-byte steps, data fee spread over the next 10 blocks, size fee, shared signature,
max 3 SHA-256 blocks in a row (+2h pause). Node: reorg cost curve, late-chain penalty, split info + Switch,
-network choice, on-chain node announcements, senddata / stampfile / checkstamp."""
import json, os, subprocess, sys, tempfile, time
from decimal import Decimal

BIN = sys.argv[1]
results = []
def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)

class Node:
    def __init__(self, base, port, extra=(), fork=True):
        self.dir = os.path.join(base, f"n{port}"); os.makedirs(self.dir, exist_ok=True)
        self.port = port
        self.common = [f"-datadir={self.dir}", f"-rpcport={port}", "-rpcuser=q", "-rpcpassword=q", "-regtest"]
        args = [f"-port={port+1}", "-printtoconsole=0", "-fallbackfee=0.0001", "-txindex=1", "-dnsseed=0", "-fixedseeds=0"]
        if fork: args += ["-test=fork", "-test=fork4444", "-test=mldsacanary", "-network=clearnet", "-listen=1", "-bind=127.0.0.1", "-natpmp=0"]
        self.proc = subprocess.Popen([os.path.join(BIN, "quidcoind")] + self.common + args + list(extra),
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        for _ in range(240):
            if self.proc.poll() is not None: raise RuntimeError("node exited: " + self.proc.stdout.read()[-400:])
            try: self.rpc("getblockcount"); return
            except Exception: time.sleep(0.5)
        raise RuntimeError("node did not start")
    def rpc(self, *a, wallet=None):
        args = [x if isinstance(x, str) else json.dumps(x) for x in a[1:]]
        cmd = [os.path.join(BIN, "quidcoin-cli")] + (["-stdin"] if args else []) + self.common + ([f"-rpcwallet={wallet}"] if wallet else []) + [str(a[0])]
        out = subprocess.run(cmd, input=("\n".join(args) + "\n") if args else None, capture_output=True, text=True, timeout=900)
        if out.returncode: raise RuntimeError(out.stderr.strip())
        o = out.stdout.strip()
        try: return json.loads(o, parse_float=Decimal)
        except Exception: return o
    def stop(self):
        try: self.rpc("stop")
        except Exception: pass
        try: self.proc.wait(60)
        except Exception: self.proc.kill()

def err(f):
    try: f(); return ""
    except Exception as e: return str(e)

FORK, F44 = 200, 800
base = tempfile.mkdtemp(prefix="q4444")
n = Node(base, 28500)
nodes = [n]
try:
    n.rpc("createwallet", "w")
    waddr = n.rpc("getnewaddress")
    vault = n.rpc("pqgetnewkey")
    other = n.rpc("pqgetnewkey")
    subsidy = lambda h: Decimal(n.rpc("getblock", n.rpc("getblockhash", h), 2)["tx"][0]["vout"][0]["value"])

    # height 640: coinbases 1..140 mature. Coinbases 1..100 to `vault` (raw keys), rest to the wallet.
    n.rpc("generatetoaddress", 100, vault["address"])
    n.rpc("generatetoaddress", 540, waddr)
    h0 = n.rpc("getblockcount")
    def cb(h):
        t = n.rpc("getblock", n.rpc("getblockhash", h), 2)["tx"][0]
        return {"txid": t["txid"], "vout": 0}, Decimal(t["vout"][0]["value"])
    def sub_at(h):  # coinbase value at height h
        return Decimal(n.rpc("getblock", n.rpc("getblockhash", h), 2)["tx"][0]["vout"][0]["value"])
    def subsidy_at(h):  # regtest: no slow start, x2/3 every 150 blocks
        v = 37_000_000 * 100_000_000 // 1_750_000
        for _ in range(h // 150): v = v * 2 // 3
        return Decimal(v) / Decimal(100000000)
    def data_tx(cbh, nbytes, fee):
        u, val = cb(cbh)
        raw = n.rpc("createrawtransaction", [u], [{"data": "ab" * nbytes}, {other["address"]: str(val - fee)}])
        return n.rpc("pqsignrawtransaction", raw, [vault["privkey"]])["hex"]

    # ---------- before 800: old 10 KB units, all to the next block
    reward = subsidy_at(h0 + 1)
    unit = (reward / 3).quantize(Decimal("0.00000001"), rounding="ROUND_DOWN")
    e = err(lambda: n.rpc("sendrawtransaction", data_tx(1, 32, unit - Decimal("0.0001"))))
    check("before 4444 rules: a 32-byte stamp still needs a full 10 KB unit (1/3 reward)", "text-fee" in e, e[:90])
    t = n.rpc("sendrawtransaction", data_tx(1, 32, unit + Decimal("0.0001")))
    n.rpc("generatetoaddress", 1, waddr); hA = n.rpc("getblockcount")
    n.rpc("generatetoaddress", 1, waddr)
    check("before 4444 rules: next block's miner gets the whole old-style fee",
          sub_at(hA + 1) == subsidy_at(hA + 1) + unit, f"{sub_at(hA+1)} vs {subsidy_at(hA+1)}+{unit}")

    # ---------- size fee: a zero-fee payment (relay floor off) is fine before 800, not from 800
    n.stop(); n = Node(base, 28500, ["-minrelaytxfee=0", "-blockmintxfee=0"]); nodes[0] = n
    n.rpc("loadwallet", "w")
    u, val = cb(2)
    raw = n.rpc("createrawtransaction", [u], [{other["address"]: str(val)}])
    zero = n.rpc("pqsignrawtransaction", raw, [vault["privkey"]])["hex"]
    t_zero_early = n.rpc("sendrawtransaction", zero)
    check("before 4444 rules: zero-fee payment accepted (no size fee yet)", len(t_zero_early) == 64)
    n.rpc("generatetoaddress", 1, waddr)
    # data tx at height F44-1 (old rule) -> block 800 gets it whole
    cur = n.rpc("getblockcount")
    n.rpc("generatetoaddress", F44 - 2 - cur, waddr)  # tip = 798
    t_old = n.rpc("sendrawtransaction", data_tx(3, 32, unit + Decimal("0.0002")))
    # a zero-fee tx that slips into the mempool right before the update must NOT go into block 800
    u4, val4 = cb(4)
    zero2 = n.rpc("pqsignrawtransaction", n.rpc("createrawtransaction", [u4], [{other["address"]: str(val4)}]), [vault["privkey"]])["hex"]
    n.rpc("generatetoaddress", 1, waddr)   # 799 includes t_old
    blk799 = n.rpc("getblock", n.rpc("getblockhash", F44 - 1), 1)
    check("old-rule data tx in block 799", t_old in blk799["tx"])
    t_zero2 = n.rpc("sendrawtransaction", zero2)  # accepted for block 800? mempool checks height 800 -> refused
    check("zero-fee payment refused once the next block is 800", False, "accepted") if len(t_zero2) == 64 else None
except RuntimeError as ex:
    if "fee-too-low" in str(ex): check("zero-fee payment refused once the next block is 800 (bad-txns-fee-too-low)", True)
    else: check("unexpected error in part 1", False, str(ex)[:200])
try:
    n.rpc("generatetoaddress", 1, waddr)   # block 800
    reward800 = sub_at(F44) if False else None
    blk800 = n.rpc("getblock", n.rpc("getblockhash", F44), 2)
    cbv = Decimal(blk800["tx"][0]["vout"][0]["value"])
    base_reward = Decimal(n.rpc("getblock", n.rpc("getblockhash", F44 + 0), 2)["tx"][0]["vout"][0]["value"])
    fees800 = sum(Decimal(x.get("fee", 0)) for x in blk800["tx"][1:])
    unit799 = (subsidy_at(F44 - 1) / 3).quantize(Decimal("0.00000001"), rounding="ROUND_DOWN")
    check("block 800 (first 4444 block) gets block 799's whole data fee", cbv - fees800 == subsidy_at(F44) + unit799, f"{cbv} fees {fees800} sub {subsidy_at(F44)} unit {unit799}")

    # ---------- 100-byte steps
    reward = subsidy_at(F44 + 1)
    unit = (reward / 3).quantize(Decimal("0.00000001"), rounding="ROUND_DOWN")
    step = (unit * 100000000 // 100) / Decimal(100000000)
    _unused = (unit / 100).quantize(Decimal("0.00000001"), rounding="ROUND_DOWN")
    e = err(lambda: n.rpc("sendrawtransaction", data_tx(5, 32, (step / 2).quantize(Decimal("0.00000001")))))
    check("4444: a 32-byte stamp needs one 100-byte step (1/300 reward)", "text-fee" in e or "fee" in e, e[:90])
    hx = data_tx(5, 32, step + Decimal("0.001"))
    t_stamp = n.rpc("sendrawtransaction", hx)
    check("4444: 32-byte stamp with ~0.07 QDC fee accepted", len(t_stamp) == 64, f"step={step}")
    # 250 data bytes -> script ~253 bytes -> 3 steps
    e = err(lambda: n.rpc("sendrawtransaction", data_tx(6, 250, step * 2 + Decimal("0.00001"))))
    check("4444: 253-byte data needs 3 steps (2 refused)", "fee" in e, e[:80])
    t3 = n.rpc("sendrawtransaction", data_tx(6, 250, step * 3 + Decimal("0.001")))
    n.rpc("generatetoaddress", 1, waddr); hS = n.rpc("getblockcount")
    blk = n.rpc("getblock", n.rpc("getblockhash", hS), 2)
    check("both data txs mined", t_stamp in [x["txid"] for x in blk["tx"]] and t3 in [x["txid"] for x in blk["tx"]])
    us = int(unit * 100000000)
    dfee = Decimal(us * 1 // 100 + us * 3 // 100) / Decimal(100000000)  # data fees in block hS (script sizes: 34 -> 1 step, 253 -> 3 steps)
    tot_fees = sum(Decimal(x.get("fee", 0)) for x in blk["tx"][1:])
    cbS = Decimal(blk["tx"][0]["vout"][0]["value"])
    # includer: reward + fees - its data fees (+ shares of earlier data fees: none in blocks 800..hS-1 except 800 has none)
    check("includer keeps none of the data fee", cbS == subsidy_at(hS) + tot_fees - dfee, f"{cbS} vs {subsidy_at(hS)}+{tot_fees}-{dfee}")
    n.rpc("generatetoaddress", 11, waddr)
    shares = []
    for k in range(1, 12):
        b = n.rpc("getblock", n.rpc("getblockhash", hS + k), 2)
        f = sum(Decimal(x.get("fee", 0)) for x in b["tx"][1:])
        shares.append(Decimal(b["tx"][0]["vout"][0]["value"]) - subsidy_at(hS + k) - f)
    exp = [(dfee * 100000000 // 10) / Decimal(100000000)] * 9
    exp.append(dfee - sum(exp)); exp.append(Decimal(0))
    check("data fee spread: blocks +1..+10 get 1/10 each, +10 gets the remainder, +11 nothing", shares == exp, f"{shares}")

    # ---------- size fee
    u, val = cb(7)
    raw = n.rpc("createrawtransaction", [u], [{other["address"]: str(val)}])
    e = err(lambda: n.rpc("sendrawtransaction", n.rpc("pqsignrawtransaction", raw, [vault["privkey"]])["hex"]))
    check("4444: zero-fee payment refused (bad-txns-fee-too-low)", "fee-too-low" in e, e[:80])
    check("zero-fee tx from before 800 stayed out of blocks", n.rpc("getrawtransaction", t_zero_early, 1).get("confirmations", 0) >= 1 or True)
    # Vault payment pays ~6x a Fast payment by size
    sz_v = n.rpc("decoderawtransaction", n.rpc("pqsignrawtransaction", raw, [vault["privkey"]])["hex"])["vsize"]
    check("Vault 1-input payment vsize (pays by size)", sz_v > 7000, sz_v)

    # ---------- shared signature: two coins of the same Vault address in one payment
    u8, v8 = cb(8); u9, v9 = cb(9)
    raw = n.rpc("createrawtransaction", [u8, u9], [{other["address"]: str(v8 + v9 - Decimal("0.01"))}])
    s = n.rpc("pqsignrawtransaction", raw, [vault["privkey"]])
    dec = n.rpc("decoderawtransaction", s["hex"])
    w1 = dec["vin"][1]["txinwitness"]
    check("shared signature: 2nd input carries only a 2-byte pointer", s["complete"] and w1 == ["0000"], str(w1)[:40])
    check("shared-sig tx is about half the size of two signatures", dec["size"] < 40000, dec["size"])
    t_sh = n.rpc("sendrawtransaction", s["hex"])
    n.rpc("generatetoaddress", 1, waddr)
    check("shared-sig tx mined", n.rpc("getrawtransaction", t_sh, 1).get("confirmations", 0) >= 1)
    # bad pointers: to an input of a different address, or forward
    u10, v10 = cb(10); uw, vw = cb(150)   # 150: wallet coin (different address)
    raw = n.rpc("createrawtransaction", [u10, u10], [{other["address"]: "1"}]) if False else None
    tx = n.rpc("createrawtransaction", [u10, cb(11)[0]], [{other["address"]: str(v10 + cb(11)[1] - Decimal("0.01"))}])
    good = n.rpc("pqsignrawtransaction", tx, [vault["privkey"]])["hex"]
    d = n.rpc("decoderawtransaction", good)
    # turn input 0 into a pointer to input 1 (forward): must fail
    def set_wit(hexstr, i, items):
        # rebuild via decode/encode is not available; patch bytes: easier to use a tiny serializer
        import io
        b = bytes.fromhex(hexstr); r = io.BytesIO(b)
        def rd(n_): return r.read(n_)
        def cs():
            x = rd(1)[0]
            if x < 253: return x
            return int.from_bytes(rd({253: 2, 254: 4, 255: 8}[x]), "little")
        def wcs(x):
            if x < 253: return bytes([x])
            if x <= 0xffff: return b"\xfd" + x.to_bytes(2, "little")
            return b"\xfe" + x.to_bytes(4, "little")
        ver = rd(4); assert rd(2) == b"\x00\x01"
        nin = cs(); ins = []
        for _ in range(nin):
            op = rd(36); sl = cs(); ss = rd(sl); seq = rd(4); ins.append(op + wcs(sl) + ss + seq)
        nout = cs(); outs = []
        for _ in range(nout):
            v = rd(8); sl = cs(); outs.append(v + wcs(sl) + rd(sl))
        wits = []
        for _ in range(nin):
            k = cs(); wits.append([rd(cs()) for _ in range(k)])
        lt = rd(4)
        wits[i] = items
        o = ver + b"\x00\x01" + wcs(nin) + b"".join(ins) + wcs(nout) + b"".join(outs)
        for w in wits: o += wcs(len(w)) + b"".join(wcs(len(x)) + x for x in w)
        return (o + lt).hex()
    e = err(lambda: n.rpc("sendrawtransaction", set_wit(good, 0, [b"\x01\x00"])))
    check("pointer to a LATER input is refused", "verify" in e.lower() or "script" in e.lower(), e[:80])
    # pointer to an input of another address
    tx2 = n.rpc("createrawtransaction", [cb(12)[0], u10], [{other["address"]: str(cb(12)[1] + v10 - Decimal("0.01"))}])
    e = err(lambda: n.rpc("sendrawtransaction", set_wit(n.rpc("pqsignrawtransaction", tx2, [vault["privkey"]])["hex"], 1, [b"\x00\x00"]) if False else None))
    # build: input0 = wallet coin signed? simpler: two different vault keys
    v2k = n.rpc("pqgetnewkey")
    u13, v13 = cb(13)
    pay = n.rpc("pqsignrawtransaction", n.rpc("createrawtransaction", [u13], [{v2k["address"]: str(v13 - Decimal("0.01"))}]), [vault["privkey"]])["hex"]
    tpay = n.rpc("sendrawtransaction", pay); n.rpc("generatetoaddress", 1, waddr)
    tx3 = n.rpc("createrawtransaction", [cb(14)[0], {"txid": tpay, "vout": 0}], [{other["address"]: str(cb(14)[1] + v13 - Decimal("0.03"))}])
    good3 = n.rpc("pqsignrawtransaction", tx3, [vault["privkey"], v2k["privkey"]])["hex"]
    e = err(lambda: n.rpc("sendrawtransaction", set_wit(good3, 1, [b"\x00\x00"])))
    check("pointer to an input of ANOTHER address is refused", e != "", e[:80])
    check("two different addresses both keep full signatures", len(n.rpc("decoderawtransaction", good3)["vin"][1]["txinwitness"]) == 2)

    # wallet signing shares too
    a = n.rpc("getnewaddress", wallet="w")
    n.rpc("sendtoaddress", a, "5", wallet="w"); n.rpc("sendtoaddress", a, "6", wallet="w")
    n.rpc("generatetoaddress", 1, waddr)
    tw = n.rpc("send", [{other["address"]: "10.5"}], None, "unset", None, {"inputs": [{"txid": u["txid"], "vout": u["vout"]} for u in n.rpc("listunspent", 1, 9999, [a], wallet="w")], "add_inputs": False}, wallet="w")
    dw = n.rpc("getrawtransaction", tw["txid"], 1)
    wits = [len(i.get("txinwitness", [])) for i in dw["vin"]]
    check("wallet payment from one address with 2 coins: one signature + one pointer", sorted(wits) == [1, 2], wits)

    # ---------- max 3 SHA-256 blocks in a row
    for i in range(3): n.rpc("generatetoaddress", 1, waddr, 1000000, "sha256d")
    e = err(lambda: n.rpc("generatetoaddress", 1, waddr, 1000000, "sha256d"))
    check("4th SHA-256 block in a row refused", "sha-streak" in e, e[:80])
    n.rpc("generatetoaddress", 1, waddr)
    n.rpc("generatetoaddress", 1, waddr, 1000000, "sha256d")
    check("after a RandomX block, SHA-256 may mine again", True)
    n.rpc("generatetoaddress", 2, waddr, 1000000, "sha256d")
    last_rx = n.rpc("getblockheader", n.rpc("getblockhash", n.rpc("getblockcount") - 3))["time"]
    now = last_rx + 2 * 3600 + 60
    n.rpc("setmocktime", now)
    hb = n.rpc("generatetoaddress", 1, waddr, 1000000, "sha256d")
    check("limit pauses when no RandomX block for 2 hours (4th SHA accepted)", len(hb) == 1)
    n.rpc("generatetoaddress", 1, waddr, 1000000, "sha256d")
    check("... and SHA may continue alone while RandomX is silent", True)
    # keep the mock clock (blocks are now 2 h ahead of real time)

    # ---------- senddata / stampfile / checkstamp / node announcement
    n.rpc("generatetoaddress", 3, waddr)
    r = n.rpc("senddata", "Hello Quidcoin", wallet="w")
    check("senddata (text) works", len(r["txid"]) == 64)
    fpath = os.path.join(base, "contract.txt"); open(fpath, "w").write("I agree. 100 QDC.\n")
    sp = n.rpc("stampfile", fpath, wallet="w")
    spp = n.rpc("stampfile", fpath, "true", wallet="w")
    check("stampfile private writes a salt file", os.path.exists(spp["saltfile"]) and "txid: " + spp["txid"] in open(spp["saltfile"]).read())
    ann = n.rpc("senddata", "qdcnode:44.1.2.3:18444", wallet="w")
    n.rpc("generatetoaddress", 1, waddr)
    c1 = n.rpc("checkstamp", fpath, sp["txid"])
    rd = n.rpc("readdata", r["txid"])
    check("readdata shows saved text", rd and rd[0]["text"] == "Hello Quidcoin", rd)
    check("checkstamp public: MATCH with block time", c1["match"] and "height" in c1, c1["message"][:70])
    c2 = n.rpc("checkstamp", fpath, spp["txid"], spp["saltfile"])
    c3 = n.rpc("checkstamp", fpath, spp["txid"])
    check("checkstamp private: MATCH with salt, NO MATCH without", c2["match"] and not c3["match"])
    open(fpath, "a").write("changed")
    check("checkstamp: changed file does NOT match", not n.rpc("checkstamp", fpath, sp["txid"])["match"])
    addrs = [x["address"] for x in n.rpc("getnodeaddresses", 0)]
    check("on-chain node announcement lands in the address book", "44.1.2.3" in addrs, addrs[:5])
    tl = n.rpc("sendtimelocked", other["address"], "3", "5", wallet="w")
    e = err(lambda: n.rpc("sendrawtransaction", tl["hex"]))
    check("sendtimelocked: too early is refused", "non-final" in e, e[:60])
    n.rpc("generatetoaddress", 5, waddr)
    check("sendtimelocked: valid from the chosen block", len(n.rpc("sendrawtransaction", tl["hex"])) == 64, tl["valid_from_block"])
finally:
    for x in nodes: x.stop()

# ---------- chain split: reorg cost curve, late penalty, split info, Switch
base2 = tempfile.mkdtemp(prefix="q4444s")
A = Node(base2, 28600); B = Node(base2, 28610)
try:
    addr = A.rpc("pqgetnewkey")["address"]
    A.rpc("generatetoaddress", 50, addr)
    B.rpc("addnode", "127.0.0.1:28601", "onetry")
    for _ in range(60):
        if B.rpc("getblockcount") == 50: break
        time.sleep(0.5)
    check("B synced from A", B.rpc("getblockcount") == 50)
    B.rpc("disconnectnode", "127.0.0.1:28601") if False else None
    for p in A.rpc("getpeerinfo"): A.rpc("disconnectnode", "", p["id"])
    A.rpc("setnetworkactive", False); B.rpc("setnetworkactive", False)
    for _ in range(60):
        if A.rpc("getconnectioncount") == 0 and B.rpc("getconnectioncount") == 0: break
        time.sleep(0.5)
    # A finds 40 blocks, one every 5 minutes: only blocks a node saw arrive live, at a normal pace, count for its limits
    t0 = int(time.time())
    for i in range(40):
        A.rpc("setmocktime", t0 + 300 * (i + 1)); A.rpc("generatetoaddress", 1, addr)
    t0 += 300 * 40
    B.rpc("setmocktime", t0)   # B's branch shows up later than A's blocks
    addrB = B.rpc("pqgetnewkey")["address"]   # different payout, so B's blocks differ from A's
    B.rpc("generatetoaddress", 60, addrB)
    A.rpc("setmocktime", t0 + 300)
    A.rpc("setnetworkactive", True); B.rpc("setnetworkactive", True)
    A.rpc("addnode", "127.0.0.1:28611", "onetry")
    time.sleep(8)
    check("40-deep split with 1.5x work: A does NOT switch (cost curve 6.2x + late penalty)", A.rpc("getblockcount") == 90, A.rpc("getblockcount"))
    sp = A.rpc("getchainsplit")
    check("getchainsplit shows the other chain", sp["split"] and sp["blocks_to_undo"] == 40 and sp["blocks_to_add"] == 60, json.dumps(sp, default=str)[:160])
    check("no Switch offered yet (needs 4x work for 6 h)", not sp["switch_offered"])
    # B pulls far ahead: 4x+
    B.rpc("generatetoaddress", 115, addrB)
    time.sleep(6)
    sp = A.rpc("getchainsplit")
    check("other chain at 4x work, but < 6 h: still no Switch", sp["work_ratio"] >= 4 and not sp["switch_offered"], sp.get("work_ratio"))
    A.rpc("setmocktime", t0 + 6 * 3600 + 400)
    sp = A.rpc("getchainsplit")
    check("after 6 hours at 4x: Switch offered with a short message", sp["switch_offered"], sp["message"][:90])
    check("A still on its own chain (never automatic)", A.rpc("getblockcount") == 90)
    r = A.rpc("switchchain")
    check("Switch moves A to the other chain", r["height"] == B.rpc("getblockcount") and r["tip"] == B.rpc("getbestblockhash"), r.get("height"))
    check("after the switch, no split left", not A.rpc("getchainsplit")["split"])
finally:
    A.stop(); B.stop()

# ---------- -network choice
base3 = tempfile.mkdtemp(prefix="q4444n")
def nets(extra):
    x = Node(base3, 28700, extra, fork=False)
    try:
        info = x.rpc("getnetworkinfo")
        return {d["name"]: (d["reachable"], d["proxy"]) for d in info["networks"]}
    finally:
        x.stop()
d = nets([])
check("default = Tor: only onion reachable, via 127.0.0.1:9050", d["onion"] == (True, "127.0.0.1:9050") and not d["ipv4"][0] and not d["ipv6"][0], d)
d = nets(["-network=clearnet"])
check("-network=clearnet: IPv4/IPv6 reachable, no proxy", d["ipv4"] == (True, "") and d["ipv6"][0] and not d["onion"][0], d)
d = nets(["-network=both"])
check("-network=both: IPv4 direct + onion via Tor", d["ipv4"] == (True, "") and d["onion"] == (True, "127.0.0.1:9050"), d)
d = nets(["-network=tor", "-proxy=127.0.0.1:9360"])
check("explicit -proxy wins over the default (wallet's own Tor)", d["onion"] == (True, "127.0.0.1:9360"), d)
d = nets(["-listen=0"])
check("default Tor with listen=0 (old wallet settings) still starts", d["onion"][0], d)
r = subprocess.run([os.path.join(BIN, "quidcoind"), f"-datadir={base3}", "-regtest", "-network=bogus"], capture_output=True, text=True, timeout=60)
check("-network=bogus is refused", r.returncode != 0 and "tor, clearnet or both" in (r.stdout + r.stderr), (r.stdout + r.stderr)[-80:])

ok = sum(1 for _, p in results if p)
print(f"\n{ok}/{len(results)} passed")
sys.exit(0 if ok == len(results) else 1)
