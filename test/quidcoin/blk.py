"""Tiny block/tx (de)serializer for Quidcoin attack tests."""
import hashlib, struct
def dsha(b): return hashlib.sha256(hashlib.sha256(b).digest()).digest()
def rvar(b, i):
    n = b[i]
    if n < 0xfd: return n, i + 1
    if n == 0xfd: return struct.unpack_from('<H', b, i + 1)[0], i + 3
    if n == 0xfe: return struct.unpack_from('<I', b, i + 1)[0], i + 5
    return struct.unpack_from('<Q', b, i + 1)[0], i + 9
def wvar(n):
    if n < 0xfd: return bytes([n])
    if n <= 0xffff: return b'\xfd' + struct.pack('<H', n)
    if n <= 0xffffffff: return b'\xfe' + struct.pack('<I', n)
    return b'\xff' + struct.pack('<Q', n)
def rbytes(b, i):
    n, i = rvar(b, i); return b[i:i + n], i + n
class Tx:
    def parse(self, b, i):
        self.version = b[i:i + 4]; i += 4
        seg = b[i] == 0 and b[i + 1] == 1
        if seg: i += 2
        n, i = rvar(b, i); self.vin = []
        for _ in range(n):
            prev = b[i:i + 36]; i += 36; s, i = rbytes(b, i); seq = b[i:i + 4]; i += 4; self.vin.append([prev, s, seq])
        n, i = rvar(b, i); self.vout = []
        for _ in range(n):
            v = struct.unpack_from('<q', b, i)[0]; i += 8; s, i = rbytes(b, i); self.vout.append([v, s])
        self.wit = []
        if seg:
            for _ in self.vin:
                k, i = rvar(b, i); items = []
                for _ in range(k): it, i = rbytes(b, i); items.append(it)
                self.wit.append(items)
        self.lock = b[i:i + 4]; i += 4
        return i
    def ser(self, witness=True):
        w = witness and any(self.wit)
        o = self.version + (b'\x00\x01' if w else b'') + wvar(len(self.vin))
        for p, s, q in self.vin: o += p + wvar(len(s)) + s + q
        o += wvar(len(self.vout))
        for v, s in self.vout: o += struct.pack('<q', v) + wvar(len(s)) + s
        if w:
            for items in self.wit:
                o += wvar(len(items)) + b''.join(wvar(len(x)) + x for x in items)
        return o + self.lock
    def txid(self): return dsha(self.ser(False))
class Block:
    def __init__(self, hexstr):
        b = bytes.fromhex(hexstr); self.hdr = bytearray(b[:80]); n, i = rvar(b, 80); self.txs = []
        for _ in range(n): t = Tx(); i = t.parse(b, i); self.txs.append(t)
    def merkle(self):
        h = [t.txid() for t in self.txs]
        while len(h) > 1:
            if len(h) % 2: h.append(h[-1])
            h = [dsha(h[k] + h[k + 1]) for k in range(0, len(h), 2)]
        return h[0]
    def fix_merkle(self): self.hdr[36:68] = self.merkle()
    def set_time(self, t): self.hdr[68:72] = struct.pack('<I', t)
    def time(self): return struct.unpack_from('<I', self.hdr, 68)[0]
    def set_nonce(self, n): self.hdr[76:80] = struct.pack('<I', n)
    def ser(self): return (bytes(self.hdr) + wvar(len(self.txs)) + b''.join(t.ser() for t in self.txs)).hex()
