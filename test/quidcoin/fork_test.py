#!/usr/bin/env python3
"""Quidcoin block-3000 update tests (regtest, switch-over at height 200 via -test=fork).
Checks: dual mining (RandomX + SHA-256d), geometric-mean chain work, Fast (ML-DSA) addresses,
the ML-DSA escape rule, text fee to the next block's miner, 1 MB text cap, 2 MB size."""
import json, os, shutil, subprocess, sys, tempfile, time
from decimal import Decimal
from math import isqrt

BIN = sys.argv[1]
results = []
def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)

class Node:
    def __init__(self, base, port, extra=()):
        self.dir = os.path.join(base, f"n{port}"); os.makedirs(self.dir, exist_ok=True)
        self.common = [f"-datadir={self.dir}", f"-rpcport={port}", "-rpcuser=q", "-rpcpassword=q", "-regtest"]
        self.proc = subprocess.Popen([os.path.join(BIN, "quidcoind")] + self.common + ["-test=fork", "-test=mldsacanary", f"-port={port+1}", "-listen=0",
                                     "-dnsseed=0", "-fixedseeds=0", "-printtoconsole=0", "-fallbackfee=0.0001", "-txindex=1"] + list(extra))
        for _ in range(240):
            try: self.rpc("getblockcount"); return
            except Exception: time.sleep(0.5)
        raise RuntimeError("node did not start")
    def rpc(self, *a):
        args = [x if isinstance(x, str) else json.dumps(x) for x in a[1:]]
        cmd = [os.path.join(BIN, "quidcoin-cli")] + (["-stdin"] if args else []) + self.common + [str(a[0])]
        out = subprocess.run(cmd, input=("\n".join(args) + "\n") if args else None, capture_output=True, text=True, timeout=900)
        if out.returncode: raise RuntimeError(out.stderr.strip())
        o = out.stdout.strip()
        try: return json.loads(o, parse_float=Decimal)
        except Exception: return o
    def stop(self):
        try: self.rpc("stop")
        except Exception: pass
        self.proc.wait(60)

def err(f):
    try: f(); return ""
    except Exception as e: return str(e)

def target(bits):
    size, word = bits >> 24, bits & 0x007fffff
    return word >> (8 * (3 - size)) if size <= 3 else word << (8 * (size - 3))
def work(bits): return (1 << 256) // (target(bits) + 1)

FORK = 200
base = tempfile.mkdtemp(prefix="qfork")
n = Node(base, 28400)
try:
    vault = n.rpc("pqgetnewkey")
    fast = n.rpc("pqgetnewkey", "fast")
    check("fast address starts with qrt1r (regtest) / qd1r", fast["address"].startswith("qdrt1r"), fast["address"][:8])
    check("fast privkey is a 32-byte seed", len(fast["privkey"]) == 64)

    # --- before the switch-over
    n.rpc("generatetoaddress", 150, vault["address"])
    h = n.rpc("generatetoaddress", 1, vault["address"], 1000000, "sha256d")[0]
    v = n.rpc("getblockheader", h)["version"]
    check("before 200: algo=sha256d still makes a RandomX block (bit 8 clear)", not (v & 0x100), hex(v))
    e = err(lambda: n.rpc("generatetoaddress", 1, fast["address"]))
    check("before 200: a block paying a Fast address is invalid", "mldsa-early" in e or "not accepted" in e or "TestBlockValidity" in e, e[:90])
    n.rpc("generatetoaddress", FORK - 1 - n.rpc("getblockcount"), vault["address"])
    check("tip is 199", n.rpc("getblockcount") == 199)

    # --- dual mining after the switch-over
    hashes = []
    for i in range(30):
        algo = "sha256d" if i % 3 != 2 else "randomx"
        hashes.append((algo, n.rpc("generatetoaddress", 1, fast["address"], 1000000, algo)[0]))
    ok_bits, ok_work = True, True
    for algo, hh in hashes:
        hd = n.rpc("getblockheader", hh)
        is_sha = bool(hd["version"] & 0x100)
        if is_sha != (algo == "sha256d"): ok_bits = False
    check("after 200: each block carries its algorithm in version bit 8", ok_bits)
    # geometric-mean chain work
    hd_prev = None; works_ok = True
    last = {"rx": None, "sha": None}
    # walk the chain from 150 to tip
    for height in range(150, n.rpc("getblockcount") + 1):
        hd = n.rpc("getblockheader", n.rpc("getblockhash", height))
        cw = int(hd["chainwork"], 16); bits = int(hd["bits"], 16)
        sha = height >= FORK and bool(hd["version"] & 0x100)
        if hd_prev is not None:
            if height < FORK:
                exp = work(bits)
            else:
                other = last["rx"] if sha else last["sha"]
                if other is None: other = 0x207fffff  # regtest SHA start bits / powLimit
                exp = isqrt(work(bits)) * isqrt(work(other))
            if cw - int(hd_prev["chainwork"], 16) != exp: works_ok = False
        last["sha" if sha else "rx"] = bits
        hd_prev = hd
    check("chain work = geometric mean of both algorithms after 200", works_ok)
    # SHA-256d proof of work is the plain block hash
    sha_h = [hh for a, hh in hashes if a == "sha256d"][0]
    hd = n.rpc("getblockheader", sha_h)
    check("SHA-256d block hash is below its target", int(sha_h, 16) <= target(int(hd["bits"], 16)))
    hdr = bytes.fromhex(n.rpc("getblockheader", sha_h, False))
    check("block header is 80 bytes (Bitcoin shape, Bitaxe-friendly)", len(hdr) == 80)

    # --- mature coins
    n.rpc("generatetoaddress", 520, fast["address"], 1000000, "randomx")
    # Fast coinbase from height 200 is now mature
    cb_block = n.rpc("getblock", n.rpc("getblockhash", FORK), 2)
    cb = cb_block["tx"][0]
    utxo = {"txid": cb["txid"], "vout": 0}
    amt = cb["vout"][0]["value"]

    # --- spend a Fast coin to a Vault address (ML-DSA signature)
    vault2 = n.rpc("pqgetnewkey")
    raw = n.rpc("createrawtransaction", [utxo], [{vault2["address"]: str(amt - Decimal("0.001"))}])
    t0 = time.time(); s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]]); dt = time.time() - t0
    check("ML-DSA signing works", s["complete"], f"{dt:.2f}s")
    txid = n.rpc("sendrawtransaction", s["hex"])
    dec = n.rpc("decoderawtransaction", s["hex"])
    check("Fast spend is small (< 6 KB)", dec["size"] < 6000, dec["size"])
    n.rpc("generatetoaddress", 1, fast["address"])
    check("Fast spend confirmed", n.rpc("getrawtransaction", txid, 1).get("confirmations", 0) >= 1)

    # Fast -> Fast is fine while ML-DSA is not broken
    cb2 = n.rpc("getblock", n.rpc("getblockhash", FORK + 1), 2)["tx"][0]
    fast2 = n.rpc("pqgetnewkey", "fast")
    raw = n.rpc("createrawtransaction", [{"txid": cb2["txid"], "vout": 0}], [{fast2["address"]: str(cb2["vout"][0]["value"] - Decimal("0.001"))}])
    s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])
    t_ff = n.rpc("sendrawtransaction", s["hex"])
    n.rpc("generatetoaddress", 1, vault["address"])
    check("Fast -> Fast payment accepted (not broken)", n.rpc("getrawtransaction", t_ff, 1).get("confirmations", 0) >= 1)

    # --- text fee
    sub = lambda hgt: None
    def text_tx(cb_height, nbytes, fee):
        c = n.rpc("getblock", n.rpc("getblockhash", cb_height), 2)["tx"][0]
        val = c["vout"][0]["value"]
        raw = n.rpc("createrawtransaction", [{"txid": c["txid"], "vout": 0}], [{"data": "ab" * nbytes}, {vault2["address"]: str(val - fee)}])
        return n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])["hex"], val
    tip = n.rpc("getblockcount")
    sats = n.rpc("getblockstats", tip, ["subsidy"])["subsidy"]
    subsidy = Decimal(sats) / Decimal(100000000)
    unit = Decimal(int(sats) // 3) / Decimal(100000000)
    hx, _ = text_tx(FORK + 2, 25000, Decimal("0.01"))
    e = err(lambda: n.rpc("sendrawtransaction", hx))
    check("text without enough fee is refused", "text-fee" in e, e[:80])
    # 25,000 data bytes -> script ~25,005 bytes -> 3 units
    fee = unit * 3 + Decimal("0.01")
    hx, _ = text_tx(FORK + 3, 25000, fee)
    t_text = n.rpc("sendrawtransaction", hx)
    miner1 = n.rpc("pqgetnewkey", "fast"); miner2 = n.rpc("pqgetnewkey", "fast")
    b1 = n.rpc("generatetoaddress", 1, miner1["address"])[0]
    b2 = n.rpc("generatetoaddress", 1, miner2["address"])[0]
    blk1 = n.rpc("getblock", b1, 2); blk2 = n.rpc("getblock", b2, 2)
    check("text tx mined", any(t["txid"] == t_text for t in blk1["tx"]))
    sub1 = blk1["tx"][0]["vout"][0]["value"]; sub2 = blk2["tx"][0]["vout"][0]["value"]
    textfee = unit * 3
    # block 1 miner gets subsidy + (fee - textfee); block 2 miner gets subsidy + textfee
    check("includer does not keep the text fee", sub1 == subsidy + fee - textfee, f"{sub1} vs {subsidy}+{fee}-{textfee}")
    check("next block's miner gets the text fee", sub2 == subsidy + textfee, f"{sub2} vs {subsidy}+{textfee}")

    # 1 MB cap
    hx, _ = text_tx(FORK + 4, 1000001, Decimal("1"))
    e = err(lambda: n.rpc("sendrawtransaction", hx))
    check("more than 1,000,000 bytes of text is refused", "text-size" in e, e[:80])
    # a ~0.99 MB text tx needs many inputs for its fee (100 units)
    need = unit * 100 + Decimal("0.1")
    ins, tot, hgt = [], Decimal(0), FORK + 5
    while tot < need + Decimal("1"):
        c = n.rpc("getblock", n.rpc("getblockhash", hgt), 2)["tx"][0]; hgt += 1
        if not c["vout"][0]["scriptPubKey"]["address"] == fast["address"]: continue
        ins.append({"txid": c["txid"], "vout": 0}); tot += c["vout"][0]["value"]
    raw = n.rpc("createrawtransaction", ins, [{"data": "cd" * 999000}, {vault2["address"]: str(tot - need)}])
    s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])
    t_big = n.rpc("sendrawtransaction", s["hex"])
    bb = n.rpc("generatetoaddress", 1, vault["address"])[0]
    blkb = n.rpc("getblock", bb, 1)
    check("~1 MB text transaction mined in one block", t_big in blkb["tx"], f"block size {blkb['size']}")
    check("block with 1 MB of text is under 2,000,000 bytes", blkb["size"] <= 2000000)

    # --- ML-DSA escape rule: spend the (test-key) canary
    c4 = [c for c in n.rpc("getcanaryinfo") if c["name"].startswith("C4")]
    check("C4 canary listed (Fast address)", len(c4) == 1 and c4[0]["address"].startswith("qdrt1r"))
    c = n.rpc("getblock", n.rpc("getblockhash", hgt), 2)["tx"][0]; hgt += 1
    ins, tot = [{"txid": c["txid"], "vout": 0}], c["vout"][0]["value"]
    while tot < 600:
        c = n.rpc("getblock", n.rpc("getblockhash", hgt), 2)["tx"][0]; hgt += 1
        ins.append({"txid": c["txid"], "vout": 0}); tot += c["vout"][0]["value"]
    raw = n.rpc("createrawtransaction", ins, [{c4[0]["address"]: "550"}, {fast["address"]: str(tot - Decimal("550.1"))}])
    s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])
    t_fund = n.rpc("sendrawtransaction", s["hex"])
    n.rpc("generatetoaddress", 1, vault["address"])
    # spend the canary (needs the canary's private key: only possible here because it is a test key)
    raw = n.rpc("createrawtransaction", [{"txid": t_fund, "vout": 0}], [{c4[0]["address"]: "500"}, {vault2["address"]: "49.99"}])
    s = n.rpc("pqsignrawtransaction", raw, ["01" * 32])
    check("test canary spend signed", s["complete"])
    # 550 + 500 is above the limit of 1,000, but the 550 are spent by the same payment
    t_sp = n.rpc("sendrawtransaction", s["hex"])
    bh = n.rpc("generatetoaddress", 1, vault["address"])[0]
    check("canary paying itself: accepted and mined", t_sp in n.rpc("getblock", bh)["tx"])
    # now: Fast -> Fast refused, Fast -> Vault fine, no new Fast coinbase
    c = n.rpc("getblock", n.rpc("getblockhash", hgt), 2)["tx"][0]; hgt += 1
    raw = n.rpc("createrawtransaction", [{"txid": c["txid"], "vout": 0}], [{fast2["address"]: str(c["vout"][0]["value"] - Decimal("0.001"))}])
    s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])
    e = err(lambda: n.rpc("sendrawtransaction", s["hex"]))
    check("after the canary spend: Fast -> Fast refused", "mldsa-broken" in e, e[:80])
    raw = n.rpc("createrawtransaction", [{"txid": c["txid"], "vout": 0}], [{vault2["address"]: str(c["vout"][0]["value"] - Decimal("0.001"))}])
    s = n.rpc("pqsignrawtransaction", raw, [fast["privkey"]])
    t_esc = n.rpc("sendrawtransaction", s["hex"])
    n.rpc("generatetoaddress", 1, vault["address"])
    check("after the canary spend: Fast -> Vault accepted", n.rpc("getrawtransaction", t_esc, 1).get("confirmations", 0) >= 1)
    e = err(lambda: n.rpc("generatetoaddress", 1, fast["address"]))
    check("after the canary spend: block paying a Fast address refused", e != "", e[:80])
    # restart keeps the rule
    n.stop(); n = Node(base, 28400)
    e = err(lambda: n.rpc("generatetoaddress", 1, fast["address"]))
    check("rule survives a restart", e != "", e[:60])
finally:
    n.stop()
    shutil.rmtree(base, ignore_errors=True)

fails = [r for r in results if not r[1]]
print(f"\n{len(results) - len(fails)}/{len(results)} passed")
sys.exit(1 if fails else 0)
