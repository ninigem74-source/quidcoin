#!/usr/bin/env python3
"""Quidcoin: getblocktemplate for outside pool software (regtest -test=fork, switch-over at 200).
The "algo" setting picks RandomX (default) or SHA-256d; each template has its own version bit and difficulty.
The SHA-256d template is then mined outside the node, the way pool software does it."""
import hashlib, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fork_test_lib as L

BIN = sys.argv[1]
FORK, SHA_BIT = 200, 0x100
dsha = lambda b: hashlib.sha256(hashlib.sha256(b).digest()).digest()

def varint(n): return bytes([n]) if n < 0xfd else b"\xfd" + struct.pack("<H", n)
def push_height(h):
    b = h.to_bytes(4, "little").rstrip(b"\0")
    if b[-1] & 0x80: b += b"\0"
    return bytes([len(b)]) + b

def mine_outside(t, script):
    """Build the whole block from the template only, and search the nonce with plain SHA-256d."""
    assert not t["transactions"]
    def out(value, spk): return struct.pack("<q", value) + varint(len(spk)) + spk
    commitment = bytes.fromhex(t["default_witness_commitment"])
    sig = push_height(t["height"]) + b"\x04pool"
    vin = b"\x01" + b"\0" * 32 + b"\xff" * 4 + varint(len(sig)) + sig + b"\xff" * 4
    vout = b"\x02" + out(t["coinbasevalue"], script) + out(0, commitment)
    head, lock = struct.pack("<i", 2), struct.pack("<I", 0)
    txid = dsha(head + vin + vout + lock)
    full = head + b"\0\x01" + vin + vout + b"\x01\x20" + b"\0" * 32 + lock
    target = int(t["target"], 16)
    start = struct.pack("<i", t["version"]) + bytes.fromhex(t["previousblockhash"])[::-1] + txid + struct.pack("<II", t["curtime"], int(t["bits"], 16))
    for nonce in range(1 << 32):
        h = start + struct.pack("<I", nonce)
        if int.from_bytes(dsha(h), "little") <= target: return (h + b"\x01" + full).hex(), dsha(h)[::-1].hex()

def gbt(**kw): return n.rpc("getblocktemplate", {"rules": ["segwit"], **kw})

n = L.Node(L.tempbase(), 28520, ["-test=lwma"])
try:
    addr = n.rpc("pqgetnewkey", "vault")["address"]
    script = bytes.fromhex(n.rpc("validateaddress", addr)["scriptPubKey"])
    now = n.rpc("getblockheader", n.rpc("getblockhash", 0))["time"] + 1000
    def mine(algo, count, gap):
        global now
        for _ in range(count):
            now += gap; n.rpc("setmocktime", now); n.rpc("generatetoaddress", 1, addr, 100000000, algo)
    mine("randomx", FORK - 2, 300)
    L.check("sha256d is refused before the switch-over", "start at height 200" in L.err(lambda: gbt(algo="sha256d")))
    L.check("RandomX still works after that refusal", gbt()["height"] == FORK - 1)
    L.check("unknown algo is refused", "algo must be" in L.err(lambda: gbt(algo="scrypt")) and "algo must be" in L.err(lambda: gbt(algo=1)))
    mine("randomx", 1, 300)
    for _ in range(12): mine("sha256d", 1, 60); mine("randomx", 1, 540)

    default, sha, rx = gbt(), gbt(algo="sha256d"), gbt(algo="randomx")
    L.check("default is RandomX, as before", default["algo"] == "randomx" and not default["version"] & SHA_BIT and default["bits"] == rx["bits"])
    L.check("sha256d template has the SHA-256d version bit", sha["algo"] == "sha256d" and sha["version"] & SHA_BIT)
    L.check("each has its own difficulty", L.target(int(sha["bits"], 16)) < L.target(int(rx["bits"], 16)), f"{sha['bits']} / {rx['bits']}")
    same = True
    for _ in range(5):
        a, b = gbt(algo="sha256d"), gbt()
        same &= a["bits"] == sha["bits"] and bool(a["version"] & SHA_BIT) and b["bits"] == rx["bits"] and not b["version"] & SHA_BIT
    L.check("asking for both in turn never mixes them up", same)

    ok = True
    for _ in range(5):
        now += 60; n.rpc("setmocktime", now)
        t = gbt(algo="sha256d"); gbt()
        block, want = mine_outside(t, script)
        r = n.rpc("getblocktemplate", {"rules": ["segwit"], "mode": "proposal", "data": block})
        s = n.rpc("submitblock", block)
        hd = n.rpc("getblockheader", n.rpc("getbestblockhash"))
        ok &= r in ("", None) and s in ("", None) and hd["hash"] == want and hd["bits"] == t["bits"] and hd["height"] == t["height"]
    L.check("5 blocks mined outside the node from the template are accepted", ok, f"{r!r} {s!r}")
    L.check("next RandomX template follows them", gbt()["previousblockhash"] == n.rpc("getbestblockhash"))
    mine("randomx", 1, 300)
    L.check("RandomX mining goes on", n.rpc("getblockcount") == FORK + 29)
finally:
    n.stop()
L.done()
