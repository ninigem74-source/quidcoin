#!/usr/bin/env python3
"""Quidcoin block-9999 update (regtest: -test=fork9999 -> its rules start at height 900): data in the block reward
transaction, work of long SHA-256d runs, and a node that updates after the fork.
Usage: fork9999_test.py <folder with quidcoind and quidcoin-cli> [folder with an older version, for the late update]"""
import shutil, struct, sys, time
import fork_test_lib as lib
from fork_test_lib import *
from blk import Block

NEW, OLD = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None
fails = []
def ck(name, ok, d=''):
    print('PASS' if ok else 'FAIL', name, d, flush=True)
    if not ok: fails.append(name)
F5 = ['-test=fork', '-test=fork4444']; F9 = F5 + ['-test=fork9999']
base = tempbase(); lib.BIN = OLD or NEW
v = Node(base, 24100, F5, fork=False); v.rpc('createwallet', 'w'); a = v.rpc('getnewaddress')
now = int(time.time()) - 40000; v.rpc('setmocktime', now)
for i in range(9): v.rpc('generatetoaddress', 99 if i == 8 else 100, a)
v.rpc('setmocktime', now + 1000)
v.stop(False); lib.BIN = NEW
shutil.copytree(base + '/n24100', base + '/n24200')
def attempt(n, size):
    B = Block(n.rpc('generateblock', a, [], False)['hex'])
    B.txs[0].vout.insert(0, [0, b'\x6a\x4e' + struct.pack('<I', size - 6) + b'x' * (size - 6)]); B.fix_merkle()
    for i in range(80):
        B.set_nonce(i); e = n.rpc('submitblock', B.ser())
        if e != 'high-hash': return e or 'accepted'
n = Node(base, 24200, F9, fork=False); n.rpc('setmocktime', now + 1000)
ck('starts at height 899', n.rpc('getblockcount') == 899, n.rpc('getblockcount'))
m = 1000 + 2 * 3600
r = attempt(n, 1500000); ck('height 900: 1.5 MB in the reward transaction refused', r == 'bad-blk-text-size', r)
commitment = 38
r = attempt(n, 1001000 - commitment + 1); ck('height 900: one byte too many refused', r == 'bad-blk-text-size', r)
r = attempt(n, 1001000 - commitment); ck('height 900: exactly the limit accepted', r == 'accepted', r)
# long SHA-256d run: 3 blocks, then 2 hours without RandomX, then 3 more
work = lambda h: int(n.rpc('getblockheader', n.rpc('getblockhash', h))['chainwork'], 16)
n.rpc('generatetoaddress', 1, a, 1000000, 'randomx')
for i in range(3): n.rpc('generatetoaddress', 1, a, 1000000, 'sha256d')
n.rpc('setmocktime', now + 1000 + 3 * 3600)
for i in range(2): n.rpc('generatetoaddress', 1, a, 1000000, 'sha256d')
h = n.rpc('getblockcount'); tip = n.rpc('getbestblockhash'); w = work(h)
n.stop(False); n = Node(base, 24200, F9, fork=False)
for i in range(60):
    if n.rpc('getblockcount') == h: break
    time.sleep(.5)
ck('5 SHA-256d blocks in a row, same chain and work after a restart', n.rpc('getbestblockhash') == tip and work(h) == w, h)
n.stop(False)
if OLD:
    # An older version accepts a block that breaks the new rules, builds on it, and updates later.
    lib.BIN = OLD; v = Node(base, 24100, F5, fork=False); v.rpc('setmocktime', now + 1000)
    r = attempt(v, 1500000); v.rpc('generatetoaddress', 5, a); ck('older version accepts it and goes on', r == 'accepted' and v.rpc('getblockcount') == 905, r)
    v.stop(False); lib.BIN = NEW; v = Node(base, 24100, F9, fork=False)
    for i in range(60):
        if v.rpc('getblockcount') == 899: break
        time.sleep(.5)
    ck('after a late update it leaves the wrong blocks', v.rpc('getblockcount') == 899, v.rpc('getblockcount')); v.stop(False)
shutil.rmtree(base, ignore_errors=True)
print('%d failed' % len(fails)); sys.exit(1 if fails else 0)
