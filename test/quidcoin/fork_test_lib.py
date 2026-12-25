import json, os, shutil, subprocess, sys, tempfile, time
from decimal import Decimal
BIN = sys.argv[1]
results = []
def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)
def done():
    fails = [r for r in results if not r[1]]
    print(f"\n{len(results) - len(fails)}/{len(results)} passed")
    sys.exit(1 if fails else 0)
def tempbase(): return tempfile.mkdtemp(prefix="qtest")
def target(bits):
    size, word = bits >> 24, bits & 0x007fffff
    return word >> (8 * (3 - size)) if size <= 3 else word << (8 * (size - 3))
def compact(x):
    size = (x.bit_length() + 7) // 8
    c = (x << (8 * (3 - size))) if size <= 3 else (x >> (8 * (size - 3)))
    if c & 0x00800000: c >>= 8; size += 1
    return c | (size << 24)
def err(f):
    try: f(); return ""
    except Exception as e: return str(e)
class Node:
    def __init__(self, base, port, extra=(), fork=True):
        self.base = base
        self.dir = os.path.join(base, f"n{port}"); os.makedirs(self.dir, exist_ok=True)
        self.common = [f"-datadir={self.dir}", f"-rpcport={port}", "-rpcuser=q", "-rpcpassword=q", "-regtest"]
        self.proc = subprocess.Popen([os.path.join(BIN, "quidcoind")] + self.common + (["-test=fork", "-test=mldsacanary"] if fork else []) +
                                     [f"-port={port+1}", "-listen=0", "-dnsseed=0", "-fixedseeds=0", "-printtoconsole=0", "-txindex=1"] + list(extra))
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
    def stop(self, clean=True):
        try: self.rpc("stop")
        except Exception: pass
        self.proc.wait(60)
        if clean: shutil.rmtree(self.base, ignore_errors=True)
