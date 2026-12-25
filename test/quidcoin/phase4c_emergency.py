#!/usr/bin/env python3
"""Quidcoin: emergency difficulty rule tests (hard fork; regtest activation height 150 via -test=emergency).

Rule: if a block's time is 2+ hours after the previous block's time, its required difficulty is
halved, and halved again for each further 2 hours (never easier than the easiest allowed).
In the LWMA average such a block counts as at most 4x easier than normal.
"""
import json, os, random, shutil, subprocess, sys, tempfile, time
from decimal import Decimal

BIN = sys.argv[1]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from blk import Block

results = []
def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)

M256 = (1 << 256) - 1
def set_compact(c):
    size, word = c >> 24, c & 0x007fffff
    return word >> (8 * (3 - size)) if size <= 3 else word << (8 * (size - 3))
def get_compact(x):
    size = (x.bit_length() + 7) // 8
    compact = (x << (8 * (3 - size))) if size <= 3 else (x >> (8 * (size - 3)))
    if compact & 0x00800000:
        compact >>= 8; size += 1
    return compact | (size << 24)

GAP = 7200
def steps(times, i, act):
    """Emergency halvings of block i (needs i >= act)."""
    if i < act: return 0
    g = times[i] - times[i - 1]
    return min(g // GAP, 256) if g >= GAP else 0

def lwma(times, bits, pow_limit, act, T=300, NMAX=60):
    h = len(times) - 1
    if h < 1: return bits[0]
    N = min(NMAX, h); k = N * (N + 1) * T // 2
    sum_t, sum_w = 0, 0
    prev = times[h - N]
    for j, i in enumerate(range(h - N + 1, h + 1), 1):
        t = max(times[i], prev + 1)
        st = min(6 * T, t - prev); prev = t
        sum_w += st * j
        tg = set_compact(bits[i]); s = steps(times, i, act)
        if s > 2: tg >>= (s - 2)
        sum_t += tg // (k * N)
    return get_compact(min((sum_t * sum_w) & M256, pow_limit))

def required(times, bits, new_time, pow_limit, act):
    normal = lwma(times, bits, pow_limit, act)
    s = steps(times + [new_time], len(times), act)
    if s == 0: return normal
    tg = set_compact(normal)
    if s >= 256 or tg > (pow_limit >> s): return get_compact(pow_limit)
    return get_compact(tg << s)

PL = 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff
ACT = 150

class Node:
    def __init__(self, base, extra=()):
        self.dir = os.path.join(base, "em"); os.makedirs(self.dir, exist_ok=True)
        self.common = [f"-datadir={self.dir}", "-rpcport=27473", "-rpcuser=q", "-rpcpassword=q", "-regtest"]
        self.proc = subprocess.Popen([os.path.join(BIN, "quidcoind")] + self.common + ["-test=lwma", "-test=emergency", "-port=27474", "-listen=0",
                                     "-dnsseed=0", "-fixedseeds=0", "-printtoconsole=0"] + list(extra))
        for _ in range(240):
            try: self.rpc("getblockcount"); return
            except Exception: time.sleep(0.5)
        raise RuntimeError("node did not start")
    def rpc(self, *a):
        st = len(a) > 1
        cmd = [os.path.join(BIN, "quidcoin-cli")] + (["-stdin"] if st else []) + self.common + [str(a[0])]
        out = subprocess.run(cmd, input=("\n".join(str(x) for x in a[1:]) + "\n") if st else None, capture_output=True, text=True, timeout=900)
        if out.returncode: raise RuntimeError(out.stderr.strip())
        o = out.stdout.strip()
        try: return json.loads(o, parse_float=Decimal)
        except Exception: return o
    def stop(self):
        try: self.rpc("stop")
        except Exception: pass
        self.proc.wait(timeout=120)

def submit(node, blk, tries=20000):
    for n in range(tries):
        blk.set_nonce(n)
        r = node.rpc("submitblock", blk.ser())
        if r != "high-hash": return r if r != "" else "accepted"
    return "high-hash"

def set_bits(blk, b): blk.hdr[72:76] = b.to_bytes(4, "little")

def node_part(base):
    A = Node(base)
    try:
        addr = A.rpc("pqgetnewkey")["address"]
        clock = A.rpc("getblockheader", A.rpc("getblockhash", 0))["time"] + 60
        def tick(s):
            nonlocal clock; clock += s; A.rpc("setmocktime", clock)
        def chain():
            n = A.rpc("getblockcount")
            hs = [A.rpc("getblockheader", A.rpc("getblockhash", h)) for h in range(n + 1)]
            return [x["time"] for x in hs], [int(x["bits"], 16) for x in hs]
        def tip_bits(): return int(A.rpc("getblockheader", A.rpc("getbestblockhash"))["bits"], 16)
        def tip_time(): return A.rpc("getblockheader", A.rpc("getbestblockhash"))["time"]
        def mine1(): A.rpc("generatetoaddress", 1, addr)
        tick(0)
        # raise difficulty: 30 fast blocks (60 s), then on time up to height 148
        for i in range(148):
            tick(60 if i < 30 else 300); mine1()
        t, b = chain()
        d0 = PL / set_compact(lwma(t, b, PL, ACT))
        check("setup: difficulty raised well above the easiest (so halvings are visible)", d0 > 8, f"difficulty {d0:.1f}")

        # BEFORE activation (block 149): a 3-hour gap changes nothing
        tick(3 * 3600); mine1()
        t, b = chain()
        check("before activation: block 149 after a 3-hour gap has the normal difficulty (old rules)", b[149] == lwma(t[:149], b[:149], PL, ACT), hex(b[149]))
        # on top of 149 (block 150 = first under the new rule): get back on time first
        tick(300)
        for _ in range(15):
            tick(300); mine1()
        t, b = chain()
        normal_ok = all(b[h] == lwma(t[:h], b[:h], PL, ACT) for h in range(150, len(t)))
        check("after activation, normal 5-minute blocks: difficulty exactly as plain LWMA", normal_ok)

        # STALL: nobody finds a block for 2h05m -> half difficulty; 4h10m -> quarter
        n_before = lwma(t, b, PL, ACT)
        tick(2 * 3600 + 300); mine1()
        check("stall of 2h05m: the next block needs half the difficulty", set_compact(tip_bits()) == set_compact(get_compact(set_compact(n_before) * 2)),
              f"{hex(n_before)} -> {hex(tip_bits())}")
        t, b = chain(); n_before = lwma(t, b, PL, ACT)
        tick(4 * 3600 + 600); mine1()
        check("stall of 4h10m: the next block needs a quarter of the difficulty", tip_bits() == get_compact(set_compact(n_before) * 4),
              f"{hex(n_before)} -> {hex(tip_bits())}")
        tick(300); mine1()
        t, b = chain()
        check("right after a stall block, the next normal block is back near normal difficulty", b[-1] != b[-2] and set_compact(b[-1]) < set_compact(b[-2]),
              f"{hex(b[-2])} -> {hex(b[-1])}")

        # FAKE TIMESTAMP ABUSE: only 1h40m really passed; attacker stamps prev + 2h (needs clock+15m+) with eased bits
        for _ in range(5):
            tick(300); mine1()
        tick(100 * 60)
        pt = tip_time(); t, b = chain()
        blk = Block(A.rpc("generateblock", addr, "[]", "false")["hex"])
        blk.set_time(pt + 7200); set_bits(blk, required(t, b, pt + 7200, PL, ACT))
        r = submit(A, blk)
        check("abuse: faking a 2-hour gap when only 1h40m passed is rejected (15-minute future limit)", r == "time-too-new", r)
        blk = Block(A.rpc("generateblock", addr, "[]", "false")["hex"])
        blk.set_time(pt + 6000); set_bits(blk, get_compact(set_compact(lwma(t, b, PL, ACT)) * 2))
        r = submit(A, blk)
        check("abuse: half difficulty with a gap under 2 hours is rejected", r == "bad-diffbits", r)
        tick(20 * 60)  # now 2h passed for real
        blk = Block(A.rpc("generateblock", addr, "[]", "false")["hex"])
        blk.set_time(pt + 7200); set_bits(blk, lwma(t, b, PL, ACT))
        r = submit(A, blk)
        check("a 2-hour-gap block that claims the old (harder) difficulty is rejected (rule is exact)", r == "bad-diffbits", r)
        blk = Block(A.rpc("generateblock", addr, "[]", "false")["hex"])
        blk.set_time(pt + 7200); set_bits(blk, required(t, b, pt + 7200, PL, ACT))
        r = submit(A, blk)
        check("the honest 2-hour-gap block with half difficulty is accepted", r == "accepted", r)

        # LWMA: one huge stall (30 h -> 15 halvings, capped) must not crash the average
        for _ in range(5):
            tick(300); mine1()
        t, b = chain(); before = set_compact(lwma(t, b, PL, ACT))
        tick(30 * 3600); mine1()
        t, b = chain(); after = set_compact(lwma(t, b, PL, ACT))
        check("one 30-hour stall block: next difficulty drops by at most a third (no crash)", after < before * 1.5, f"target x{after / before:.2f}")
        for _ in range(70):
            tick(300); mine1()
        t, b = chain()
        all_ok = all(b[h] == required(t[:h], b[:h], t[h], PL, ACT) for h in range(1, len(t)))
        nxt = int(A.rpc("getmininginfo")["next"]["bits"], 16)
        check(f"Python copy of the rule matches the node on all {len(t)-1} blocks", all_ok and lwma(t, b, PL, ACT) == nxt)
        tip = A.rpc("getbestblockhash"); height = len(t) - 1
    finally:
        A.stop()
    # old + new blocks re-validate from scratch
    A = Node(base, ["-reindex"])
    try:
        A.rpc("setmocktime", clock)
        for _ in range(240):
            if A.rpc("getblockcount") == height: break
            time.sleep(0.5)
        check("reindex: all blocks (before and after activation) validate again, same tip", A.rpc("getbestblockhash") == tip)
    finally:
        A.stop()

def sim_part():
    """Big miner (1000x the small miner) leaves; how long do the next 100 blocks take?"""
    T = 300; PLM = int("00ffff" + "f" * 58, 16)
    L = ((1 << 256) / (PLM // 1000)) / T / 1001   # small miner hashes/s; small + big miner = 5-min blocks at start
    def run(rule, seed):
        rng = random.Random(seed)
        act = 0 if rule else 10**9
        times, bits = [0], [get_compact(PLM // 1000)]
        real = 0.0
        for h in range(1, 461):
            rate = (1001.0 if h <= 300 else 1.0) * L
            start = max(real, times[-1]); k = 0
            while True:
                nb = required(times, bits, times[-1] + GAP * k + (0 if k else 1), PLM, act)
                dt = rng.expovariate(rate / ((1 << 256) / set_compact(nb)))
                if not rule or start + dt < times[-1] + GAP * (k + 1): break
                start = times[-1] + GAP * (k + 1); k += 1
            real = start + dt
            t = max(int(real), times[-1] + 1)
            bits.append(required(times, bits, t, PLM, act)); times.append(t)
        return (times[400] - times[300]) / 3600
    no = sum(run(False, s) for s in range(4)) / 4
    yes = sum(run(True, s) for s in range(4)) / 4
    check("simulation: after a 1000x miner leaves, the rule makes the next 100 blocks come >3x sooner", yes * 3 < no, f"{no:.0f} h without, {yes:.0f} h with")

if __name__ == "__main__":
    base = tempfile.mkdtemp()
    try:
        node_part(base); sim_part()
    finally:
        shutil.rmtree(base, ignore_errors=True)
    ok = sum(1 for _, c in results if c)
    print(f"RESULT {ok}/{len(results)} passed")
    sys.exit(0 if ok == len(results) else 1)
