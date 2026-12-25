#!/usr/bin/env python3
"""Quidcoin built-in Stratum server test: acts like a Bitaxe (stock Stratum v1, version rolling).
Builds headers exactly as ASIC firmware does and checks found blocks reach the chain and pay the miner's address."""
import os, sys, json, socket, hashlib, struct, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fork_test_lib as L
BIN = sys.argv[1]
def dsha(b): return hashlib.sha256(hashlib.sha256(b).digest()).digest()

n = L.Node(L.tempbase(), 28600, ["-stratum=28610", "-stratumbind=127.0.0.1", "-stratumdiff=0.0001", "-debug=net"])
try:
    me = n.rpc("pqgetnewkey", "fast")["address"]
    other = n.rpc("pqgetnewkey")["address"]
    n.rpc("generatetoaddress", 198, other)
    s = socket.create_connection(("127.0.0.1", 28610), timeout=20)
    buf = [b""]
    def readline(timeout):
        end = time.time() + timeout
        while b"\n" not in buf[0]:
            left = end - time.time()
            if left <= 0: return None
            s.settimeout(left)
            try: d = s.recv(65536)
            except socket.timeout: return None
            if not d: return None
            buf[0] += d
        line, buf[0] = buf[0].split(b"\n", 1)
        return line.decode()
    def call(i, m, p):
        s.sendall((json.dumps({"id": i, "method": m, "params": p}) + "\n").encode())
        while True:
            r = json.loads(readline(30))
            if r.get("id") == i: return r
            msgs.append(r)
    msgs = []
    r = call(1, "mining.configure", [["version-rolling"], {"version-rolling.mask": "1fffe000", "version-rolling.min-bit-count": 2}])
    L.check("version rolling offered with mask 1fffe000", r["result"].get("version-rolling.mask") == "1fffe000")
    r = call(2, "mining.subscribe", ["bitaxe/test"])
    en1, en2size = r["result"][1], r["result"][2]
    L.check("subscribe gives extranonce1 + 4-byte extranonce2", len(en1) == 8 and en2size == 4)
    r = call(3, "mining.authorize", [me + ".bitaxe1", "x"])
    L.check("authorize with a Quidcoin address as user name", r["result"] is True)
    # before the update (next block 199 < 200): no job yet
    time.sleep(2)
    f_sock_timeout = s.gettimeout()
    def next_notify(timeout=30):
        end = time.time() + timeout
        for m in list(msgs):
            if m.get("method") == "mining.notify": msgs.remove(m); return m["params"]
        while time.time() < end:
            line = readline(end - time.time())
            if not line: break
            m = json.loads(line)
            if m.get("method") == "mining.notify": return m["params"]
        return None
    early = next_notify(3)
    L.check("no SHA-256d job before the update", early is None)
    n.rpc("generatetoaddress", 1, other)     # tip 199 -> next block 200
    job = next_notify(30)
    L.check("job arrives at the update", job is not None)
    found = 0; rolled = False
    for round_ in range(3):
        jid, prevh, cb1, cb2, branch, ver, nbits, ntime, clean = job
        en2 = "%08x" % (round_ + 7)
        cb = bytes.fromhex(cb1 + en1 + en2 + cb2)
        root = dsha(cb)
        for b in branch: root = dsha(root + bytes.fromhex(b))
        prev = b"".join(bytes.fromhex(prevh)[i:i+4][::-1] for i in range(0, 32, 4))
        target = L.target(int(nbits, 16))
        vbits = 0x00002000 * (round_ + 1)
        version = (int(ver, 16) & ~0x1fffe000) | vbits
        for nonce in range(1 << 20):
            hdr = struct.pack("<I", version) + prev + root + struct.pack("<II", int(ntime, 16), int(nbits, 16)) + struct.pack("<I", nonce)
            h = dsha(hdr)
            if int.from_bytes(h, "little") <= target: break
        before = n.rpc("getblockcount")
        r = call(10 + round_, "mining.submit", [me + ".bitaxe1", jid, en2, ntime, "%08x" % nonce, "%08x" % vbits])
        L.check(f"share {round_+1} accepted", r["result"] is True, r.get("error"))
        time.sleep(1)
        if n.rpc("getblockcount") == before + 1:
            found += 1
            blk = n.rpc("getblock", n.rpc("getbestblockhash"), 2)
            pay = blk["tx"][0]["vout"][0]["scriptPubKey"].get("address")
            rolled |= (blk["version"] & 0x1fffe000) == vbits
            L.check(f"block {round_+1} is SHA-256d and pays the miner's address", (blk["version"] & 0x100) and pay == me, f"{hex(blk['version'])} {pay}")
        job = next_notify(30)
    L.check("3 blocks found through Stratum", found == 3)
    L.check("rolled version bits kept in the block", rolled)
    r = call(20, "mining.submit", [me, "nojob", "00000000", ntime, "00000000"])
    L.check("unknown/stale job refused", r["result"] is False)
finally:
    n.stop()
L.done()
