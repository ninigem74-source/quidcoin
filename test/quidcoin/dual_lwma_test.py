#!/usr/bin/env python3
"""Quidcoin dual mining difficulty test (regtest -test=lwma -test=fork, switch-over at 200).
Each algorithm has its own LWMA (60 blocks, 10-minute target) and its own emergency rule.
A Python model of the rule is compared with the node for every block."""
import os, sys, time, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fork_test_lib as L

BIN = sys.argv[1]
FORK, PL = 200, 0x7fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff
SHA_START = 0x207fffff
M256 = (1 << 256) - 1

def old_lwma(chain):  # chain: list of (time,bits,algo); next block height len(chain)
    T, h = 300, len(chain) - 1
    if h < 1: return chain[0][1]
    N = min(60, h); k = N * (N + 1) * T // 2
    st_t = st_w = 0; prev = chain[h - N][0]
    for j, i in enumerate(range(h - N + 1, h + 1), 1):
        t = max(chain[i][0], prev + 1); st = min(6 * T, t - prev); prev = t
        st_w += st * j; st_t += L.target(chain[i][1]) // (k * N)
    return L.compact(min((st_t * st_w) & M256, PL))

def esteps(t, prev): g = t - prev; return 0 if g < 7200 else min(g // 7200, 256)
def ease(bits, s):
    if s == 0: return bits
    tg = L.target(bits)
    if s >= 256 or tg > (PL >> s): return L.compact(PL)
    return L.compact(tg << s)

def dual(chain, algo, new_time):
    T = 600; H = len(chain)
    blocks = []; base = None
    for hh in range(H - 1, -1, -1):
        if len(blocks) >= 61: break
        if algo == 1 and hh < FORK: base = chain[hh][0]; break
        if chain[hh][2] == algo: blocks.append(hh)
    if not blocks:
        bits = SHA_START if algo == 1 else chain[-1][1]
        return ease(bits, esteps(new_time, base)) if base is not None else bits
    if len(blocks) > 60: N = 60; prev = chain[blocks[60]][0]
    elif base is not None: N = len(blocks); prev = base
    else:
        N = len(blocks) - 1
        if N < 1: return chain[blocks[0]][1]
        prev = chain[blocks[N]][0]
    k = N * (N + 1) * T // 2; st_t = st_w = 0; prev_raw = prev
    for j in range(1, N + 1):
        hh = blocks[N - j]; bt, bb, _ = chain[hh]
        raw_prev = prev_raw; prev_raw = bt
        t = max(bt, prev + 1); st = min(6 * T, t - prev); prev = t
        st_w += st * j
        tg = L.target(bb)
        s = esteps(bt, raw_prev) if hh >= FORK else 0
        if s > 2: tg >>= (s - 2)
        st_t += tg // (k * N)
    normal = L.compact(min((st_t * st_w) & M256, PL))
    return ease(normal, esteps(new_time, chain[blocks[0]][0]))

def required(chain, algo, t):
    return old_lwma(chain) if len(chain) < FORK else dual(chain, algo, t)

n = L.Node(L.tempbase(), 28500, ["-test=lwma"])
try:
    addr = n.rpc("pqgetnewkey", "vault")["address"]
    g = n.rpc("getblockheader", n.rpc("getblockhash", 0))
    chain = [(g["time"], int(g["bits"], 16), 0)]
    now = g["time"] + 1000
    plan = []
    plan += [(0, 300)] * 199                       # before: RandomX every 5 minutes
    for i in range(150):                           # after: SHA every 60 s (fast), RandomX every 600 s
        plan.append((1, 60) if i % 2 == 0 else (0, 540))
    plan.append((1, 5 * 3600))                     # SHA silent 5 h -> 2 emergency halvings
    plan += [(0, 600), (1, 600)] * 10
    mismatches = 0
    for idx, (algo, gap) in enumerate(plan):
        now += gap
        n.rpc("setmocktime", now)
        exp = required(chain, algo, now)
        hsh = n.rpc("generatetoaddress", 1, addr, 100000000, "sha256d" if algo else "randomx")[0]
        hd = n.rpc("getblockheader", hsh)
        bits = int(hd["bits"], 16); a = 1 if (hd["height"] >= FORK and hd["version"] & 0x100) else 0
        if bits != exp or a != algo or hd["time"] != now:
            mismatches += 1
            if mismatches < 5: print("mismatch at", hd["height"], hex(bits), hex(exp), a, algo, hd["time"], now)
        chain.append((hd["time"], bits, a))
    L.check("node difficulty matches the model for every block (both algorithms)", mismatches == 0, f"{len(plan)} blocks")
    sha_bits = [b for (t, b, a) in chain[FORK:] if a == 1]
    rx_bits = [b for (t, b, a) in chain[FORK:] if a == 0]
    L.check("fast SHA-256d blocks made SHA difficulty go up", L.target(sha_bits[149 // 2]) < L.target(sha_bits[0]))
    L.check("RandomX difficulty follows its own blocks (not SHA's)", L.target(rx_bits[70]) > L.target(sha_bits[70]))
    em = chain[350]; prev_sha = [b for (t, b, a) in chain[:350] if a == 1][-1]
    L.check("SHA block after 5 silent hours is easier (emergency, per algorithm)", em[2] == 1 and L.target(em[1]) > L.target(prev_sha), f"{hex(em[1])} vs {hex(prev_sha)}")
finally:
    n.stop()
L.done()
