#!/usr/bin/env python3
"""Wallet 0.5 tools test: sign/verify message, escrow (2-of-3), inheritance letter + cancel,
certificate check (findstamp), payment request. Usage: wallet05_test.py <bindir>"""
import json, os, shutil, subprocess, sys, tempfile, time, hashlib

B = sys.argv[1]
D = tempfile.mkdtemp(prefix="qwallet05")
os.makedirs(D + "/files")
PORT = 28643
P = F = 0
def ok(n):
    global P; P += 1; print("PASS", n)
def bad(n, why=""):
    global F; F += 1; print("FAIL", n, "::", str(why)[:300])
def cli(*a, w=None, raw=False):
    cmd = [f"{B}/quidcoin-cli", "-regtest", f"-datadir={D}", f"-rpcport={PORT}"] + ([f"-rpcwallet={w}"] if w else []) + [(str(x).lower() if isinstance(x, bool) else str(x)) for x in a]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0: raise RuntimeError(r.stderr.strip())
    out = r.stdout.strip()
    if raw: return out
    try: return json.loads(out)
    except Exception: return out
def err(*a, w=None):
    try: cli(*a, w=w); return ""
    except RuntimeError as e: return str(e)
def check(name, cond, why=""):
    ok(name) if cond else bad(name, why)

node = subprocess.Popen([f"{B}/quidcoind", "-regtest", f"-datadir={D}", f"-port={PORT+1}", f"-rpcport={PORT}", "-listen=0",
                         "-printtoconsole=0", "-fallbackfee=0.0002", "-txindex=0", "-test=fork", "-test=fork4444"])
for _ in range(90):
    try: cli("getblockcount"); break
    except Exception: time.sleep(1)
try:
    cli("createwallet", "w"); cli("createwallet", "heir")
    vault_addr = cli("getnewaddress", "", "vault", w="w")
    mine = vault_addr
    cli("generatetoaddress", 820, mine)  # past the fork tests (200, 800) and coinbase maturity
    fast_addr = cli("getnewaddress", "f", "fast", w="w")
    check("wallet has Vault qd1z and Fast qd1r addresses", "1z" in vault_addr[:6] and "1r" in fast_addr[:6], (vault_addr, fast_addr))

    # 1) Sign / verify message
    msg = "I own this address. 18 Dec 2026"
    t = time.time(); sv = cli("signmessage", vault_addr, msg, w="w", raw=True); tv = time.time() - t
    check(f"sign with Vault address ({len(sv)} chars, {tv:.1f}s)", 39000 < len(sv) < 41000, len(sv))
    check("verify Vault signature = true", cli("verifymessage", vault_addr, sv, msg) is True)
    check("verify with changed message = false", cli("verifymessage", vault_addr, sv, msg + ".") is False)
    other = cli("getnewaddress", "", "vault", w="w")
    check("verify with another address = false", cli("verifymessage", other, sv, msg) is False)
    tampered = sv[:5000] + ("A" if sv[5000] != "A" else "B") + sv[5001:]
    check("verify with one changed letter in the signature = false", cli("verifymessage", vault_addr, tampered, msg) is False)
    sf = cli("signmessage", fast_addr, msg, w="w", raw=True)
    check(f"sign with Fast address ({len(sf)} chars)", 6900 < len(sf) < 7100, len(sf))
    check("verify Fast signature = true", cli("verifymessage", fast_addr, sf, msg) is True)
    check("Fast signature does not verify for the Vault address", cli("verifymessage", vault_addr, sf, msg) is False)
    spaced = "\n".join(sv[i:i+76] for i in range(0, len(sv), 76))
    check("signature split over many lines (copy/paste) still verifies", cli("verifymessage", vault_addr, spaced, msg) is True)
    heir_addr = cli("getnewaddress", "", "vault", w="heir")
    e = err("signmessage", heir_addr, msg, w="w")
    check("cannot sign for an address of another wallet", "does not have the key" in e, e)
    check("unicode message (Hindi) signs and verifies", cli("verifymessage", fast_addr, cli("signmessage", fast_addr, "नमस्ते QDC", w="w", raw=True), "नमस्ते QDC") is True)

    # 2) Escrow: buyer, seller, judge (2 of 3)
    keys = [cli("pqgetnewkey") for _ in range(3)]
    kfiles = []
    for i, k in enumerate(keys):
        p = f"{D}/files/key{i}.txt"
        open(p, "w").write(f"Quidcoin escrow / vault key. SECRET: anyone with this file is one of the 3 signers.\r\npublic key: {k['pubkey']}\r\nprivate key: {k['privkey']}\r\n")
        kfiles.append(p)
    pks = ",".join(k["pubkey"] for k in keys)
    esc = cli("pqcreatemultisig", json.dumps([k["pubkey"] for k in keys]))["address"]
    seller = cli("getnewaddress", "", "fast", w="heir"); buyer_refund = cli("getnewaddress", "", "fast", w="w")
    e = err("sharedvaultpay", pks, seller, "all", kfiles[0])
    check("escrow with no coins says so", "has no coins" in e, e)
    cli("sendtoaddress", esc, 6, w="w"); cli("sendtoaddress", esc, 4, w="w")
    cli("generatetoaddress", 1, mine)
    r1 = cli("sharedvaultpay", pks, seller, "all", kfiles[0])
    check(f"buyer starts release of ALL to seller (amount {r1['amount']}, fee {r1['fee']}), not complete yet", r1["complete"] is False and abs(float(r1["amount"]) + float(r1["fee"]) - 10) < 1e-8, r1)
    stranger = cli("pqgetnewkey")
    r_bad = cli("sharedvaultsign", pks, r1["hex"], stranger["privkey"])
    check("a key NOT in the escrow cannot finish it", r_bad["complete"] is False and "txid" not in r_bad, r_bad)
    e = err("sendrawtransaction", r1["hex"])
    check("half-signed payment is refused by the network", e != "", e)
    open(f"{D}/files/payment.txt", "w").write(r1["hex"] + "\n")
    r2 = cli("sharedvaultsign", pks, f"{D}/files/payment.txt", kfiles[1])
    check("seller adds 2nd signature (payment from a file, key from a file) and it is sent", r2["complete"] is True and len(r2.get("txid", "")) == 64, r2)
    cli("generatetoaddress", 1, mine)
    got = sum(u["amount"] for u in cli("listunspent", 1, 9999999, json.dumps([seller]), w="heir"))
    check(f"seller received {got} QDC", abs(got - float(r1["amount"])) < 1e-8, got)
    tx = cli("getrawtransaction", r2["txid"], True, cli("getbestblockhash"))
    check(f"2 escrow coins, 1 shared signature (tx {tx['size']} bytes)", len(tx["vin"]) == 2 and tx["size"] < 70000, tx["size"])
    fee_rate = float(r1["fee"]) * 1e8 / tx["vsize"]
    check(f"fee about 3 sat/vbyte ({fee_rate:.2f})", 1 <= fee_rate <= 4, fee_rate)
    # judge + buyer refund (partial amount, change back to escrow)
    cli("sendtoaddress", esc, 5, w="w"); cli("generatetoaddress", 1, mine)
    r3 = cli("sharedvaultpay", pks, buyer_refund, "2.5", keys[2]["privkey"])
    r4 = cli("sharedvaultsign", pks, r3["hex"], kfiles[0])
    cli("generatetoaddress", 1, mine)
    left = cli("scantxoutset", "start", json.dumps([f"addr({esc})"]))["total_amount"]
    check(f"judge + buyer: refund 2.5, change {left} stays in escrow", r4["complete"] is True and abs(float(left) - (5 - 2.5 - float(r3["fee"]))) < 1e-8, (r4, left))
    e = err("sharedvaultpay", pks.replace(",", ";", 1).split(";")[0], seller, "all", kfiles[0])
    check("only 1 key given: clear error", "exactly 3 public keys" in e, e)
    swapped = ",".join([keys[1]["pubkey"], keys[0]["pubkey"], keys[2]["pubkey"]])
    e = err("sharedvaultpay", swapped, seller, "all", kfiles[0])
    check("keys in another order = another (empty) address", "has no coins" in e, e)

    # 3) Inheritance letter + cancel
    # a saver wallet with a few coins (like a normal user)
    cli("createwallet", "saver")
    for amt in (7, 2.25, 0.5):
        cli("sendtoaddress", cli("getnewaddress", "", "fast", w="saver"), amt, w="w")
    cli("sendtoaddress", cli("getnewaddress", "", "vault", w="saver"), 1, w="w")
    cli("generatetoaddress", 2, mine)
    spend = round(sum(u["amount"] for u in cli("listunspent", w="saver") if u["spendable"]), 8)
    lt = cli("sendtimelocked", heir_addr, f"{spend:.8f}", 288 * 365, True, w="saver")
    check(f"letter for ALL ({spend} QDC, fee taken out) valid from block {lt['valid_from_block']}", len(lt["hex"]) > 100, lt)
    dec = cli("decoderawtransaction", lt["hex"])
    check("letter pays the heir, no change", len(dec["vout"]) == 1 and dec["vout"][0]["scriptPubKey"]["address"] == heir_addr, dec["vout"])
    e = err("sendrawtransaction", lt["hex"])
    check("letter sent too early is refused (non-final)", "non-final" in e, e)
    locked = cli("listlockunspent", w="saver")
    check(f"letter coins set aside ({len(locked)} coins)", len(locked) == len(dec["vin"]), locked)
    open(f"{D}/files/letter.txt", "w").write("QUIDCOIN INHERITANCE LETTER for Asha\r\nValid from block 1.\r\n\r\nPayment (keep this line exactly):\r\n" + lt["hex"] + "\r\n")
    c = cli("canceltimelocked", f"{D}/files/letter.txt", w="saver")
    check("cancel the letter (from the letter file)", len(c["txid"]) == 64, c)
    cli("generatetoaddress", 1, mine)
    spent = all(cli("gettxout", i["txid"], i["vout"]) in ("", None) for i in dec["vin"])
    check("cancelled letter can never be sent (its coins are spent)", spent)
    e = err("canceltimelocked", lt["hex"], w="saver")
    check("cancelling twice: clear error", "already spent" in e, e)
    check("no coins left set aside after cancel", cli("listlockunspent", w="saver") == [])
    cli("generatetoaddress", 1, mine)
    back = cli("getbalance", w="saver")
    check(f"saver has the coins back ({back} of {spend}, minus small fees)", spend - 0.01 < back < spend, back)
    lt2 = cli("sendtimelocked", heir_addr, 3, 2, w="w")
    cli("generatetoaddress", 3, mine)
    txid = cli("sendrawtransaction", lt2["hex"], raw=True)
    cli("generatetoaddress", 1, mine)
    check("a letter works once its block is reached; heir gets 3 QDC", abs(cli("getbalance", w="heir") - 3 - got) < 1e-8, (txid, cli("getbalance", w="heir")))

    # 4) Certificate check (findstamp), node without -txindex
    cert = f"{D}/files/diploma.pdf"; open(cert, "wb").write(b"%PDF-1.4 Diploma: Asha, B.Sc. 2026\n" * 50)
    s = cli("stampfile", cert, w="w"); cli("generatetoaddress", 1, mine)
    h = cli("getblockcount")
    f1 = cli("findstamp", cert)
    check(f"findstamp finds the file without a txid: {f1['message'][:60]}...", f1["found"] and f1["stamps"][0]["txid"] == s["txid"] and f1["stamps"][0]["height"] == h, f1)
    check("fingerprint = plain SHA-256 of the file", f1["fingerprint"] == hashlib.sha256(open(cert, "rb").read()).hexdigest())
    check("findstamp by fingerprint (64 hex) works too", cli("findstamp", f1["fingerprint"])["found"])
    fake = f"{D}/files/fake.pdf"; open(fake, "wb").write(open(cert, "rb").read().replace(b"B.Sc.", b"M.Sc."))
    f2 = cli("findstamp", fake)
    check("changed diploma = NOT FOUND", f2["found"] is False and f2["message"].startswith("NOT FOUND"), f2)
    sp = cli("stampfile", cert, True, w="w"); cli("generatetoaddress", 1, mine)
    f3 = cli("findstamp", cert, sp["saltfile"])
    check("private stamp found with its .qdcsalt file", f3["found"] and f3["stamps"][0]["txid"] == sp["txid"], f3)
    check("private stamp NOT found by others without the salt (public search finds only the public stamp)", [x["txid"] for x in cli("findstamp", cert)["stamps"]] == [s["txid"]])
    s2 = cli("stampfile", cert, w="w"); cli("generatetoaddress", 1, mine)
    f4 = cli("findstamp", cert)
    check("stamped twice: both listed, oldest first", [x["txid"] for x in f4["stamps"]] == [s["txid"], s2["txid"]] and "first counts" in f4["message"], f4)
    check("from_height skips older blocks", [x["txid"] for x in cli("findstamp", cert, "", h + 1)["stamps"]] == [s2["txid"]])
    e = err("findstamp", f"{D}/files/missing.pdf")
    check("missing file: clear error", "Cannot read the file" in e, e)

    # 5) Payment request
    u = cli("paymentrequest", fast_addr, 2.5, "Ravi Tea Stall", "2 cups & 1 biscuit", raw=True)
    check(f"payment request link: {u[:40]}...", u == f"quidcoin:{fast_addr}?amount=2.50&label=Ravi%20Tea%20Stall&message=2%20cups%20%26%201%20biscuit", u)
    check("amount 0 = payer chooses (no amount in link)", cli("paymentrequest", vault_addr, raw=True) == f"quidcoin:{vault_addr}")
    e = err("paymentrequest", "qdrt1qw508d6qejxtdg4y5r3zarvary0c5xw7kygt080", 1)
    check("non-Quidcoin address refused", "qd1z or qd1r" in e, e)

    # 6) help for every new command
    for c_ in ["sharedvaultpay", "sharedvaultsign", "findstamp", "paymentrequest", "canceltimelocked"]:
        hp = cli("help", c_, raw=True)
        if c_ not in hp: bad("help " + c_, hp[:80]); break
    else: ok("help text for all 5 new commands")
    hp = cli("help", "sendtimelocked", raw=True)
    check("sendtimelocked help shows subtractfee", "subtractfee" in hp)
except Exception as ex:
    bad("exception", ex)
finally:
    try: cli("stop")
    except Exception: pass
    node.wait(60)
print(f"{P}/{P + F} passed")
sys.exit(1 if F else 0)
