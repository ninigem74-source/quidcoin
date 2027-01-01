// Rules and signatures without a node. Run: node --test test/unit.test.mjs
import test from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { ml_dsa65 } from "@noble/post-quantum/ml-dsa";
import { slh_dsa_sha2_256s } from "@noble/post-quantum/slh-dsa";
import * as C from "../src/core.js";
import { makeSigner } from "../src/signer.js";

const S = makeSigner(readFileSync(new URL("../crypto/quid.wasm", import.meta.url)));
const words = "abandon ".repeat(23) + "art";
const key = C.deriver(words), CTX = C.utf8ToBytes("Quidcoin"), hash = C.sha256(CTX);
const main = C.chainParams("main");

test("signatures agree with an independent library", () => {
  const f = key("fast", 0), v = key("vault", 0);
  const nf = ml_dsa65.keygen(f), nv = slh_dsa_sha2_256s.keygen(v);
  assert.deepEqual(S.pubkey("fast", f), nf.publicKey);
  assert.deepEqual(S.pubkey("vault", v), nv.publicKey);
  const sf = S.sign("fast", f, hash), sv = S.sign("vault", v, hash);
  assert.ok(ml_dsa65.verify(nf.publicKey, hash, sf.sig, CTX));
  assert.ok(slh_dsa_sha2_256s.verify(nv.publicKey, hash, sv.sig, CTX));
  assert.ok(S.verify("fast", nf.publicKey, ml_dsa65.sign(nf.secretKey, hash, CTX), hash));
  sv.sig[9000] ^= 1; sf.sig[900] ^= 1;
  assert.ok(!S.verify("vault", sv.pk, sv.sig, hash) && !S.verify("fast", sf.pk, sf.sig, hash));
});

test("signatures are randomised and keys differ", () => {
  const f = key("fast", 0);
  assert.notDeepEqual(S.sign("fast", f, hash).sig, S.sign("fast", f, hash).sig);
  assert.notDeepEqual(key("fast", 1), f);
});

const script = (type, i) => C.scriptForPubkey(type, S.pubkey(type, key(type, i)));
const coin = (type, value, height = 10, extra) => ({ txid: C.bytesToHex(crypto.getRandomValues(new Uint8Array(32))), n: 0, value, script: script(type, 0), height, coinbase: false, ...extra });

test("addresses", () => {
  for (const t of ["fast", "vault"]) {
    const s = script(t, 0), a = C.encodeAddress(s, "qd");
    assert.ok(a.startsWith(t === "fast" ? "qd1r" : "qd1z"));
    assert.deepEqual(C.decodeAddress(a, "qd"), s);
    assert.deepEqual(C.decodeAddress(a.toUpperCase(), "qd"), s);
    assert.throws(() => C.decodeAddress(a.slice(0, -1) + (a.endsWith("q") ? "p" : "q"), "qd"));
    assert.throws(() => C.decodeAddress(a, "qdrt"));
  }
  assert.throws(() => C.decodeAddress("bc1p0xlxvlhemja6c4dqv22uapctqupfhlxm9h8z3k2e72q4k9hcz7vqzk5jj0", "qd"));
});

test("amounts", () => {
  assert.equal(C.parseAmount("2.5"), 250000000n);
  assert.equal(C.parseAmount(".00000001"), 1n);
  assert.equal(C.parseAmount("110999999.99999999"), 11099999999999999n);
  for (const bad of ["", ".", "0", "-1", "1,5", "1e3", "1.123456789", "abc"]) assert.throws(() => C.parseAmount(bad));
  assert.equal(C.formatAmount(250000000n), "2.50");
  assert.equal(C.formatAmount(-1n), "-0.00000001");
});

test("data fee before and after block 5555", () => {
  const third = (37_000_000n * C.COIN) / 1_750_000n / 3n;
  assert.equal(C.dataFee(34, 5554, main), third);
  assert.equal(C.dataFee(34, 5555, main), third / 100n);
  assert.equal(C.dataFee(0, 5555, main), 0n);
});

test("one signature per address only from block 5555", () => {
  const inputs = [coin("fast", 1n), coin("fast", 1n), coin("vault", 1n), coin("fast", 1n), coin("vault", 1n)];
  assert.deepEqual(C.signPlan(inputs, false), [-1, -1, -1, -1, -1]);
  assert.deepEqual(C.signPlan(inputs, true), [-1, 0, -1, 0, 2]);
});

test("shared signatures wait until block 5555 is there", () => {
  const coins = [coin("fast", 3n * C.COIN), coin("fast", 4n * C.COIN)];
  assert.deepEqual([5553, 5554, 5555].map((tip) => C.plan(args({ coins, tip })).shared), [false, false, true]);
});

const to = { script: script("fast", 1), amount: 5n * C.COIN };
const args = (o) => ({ type: "fast", tip: 5000, own: new Set(), chain: main, to, ...o });

test("plans add up and skip coins that are not ready", () => {
  const coins = [coin("fast", 3n * C.COIN), coin("fast", 4n * C.COIN), coin("fast", 100n * C.COIN, 4600, { coinbase: true }), coin("fast", 100n * C.COIN, -1), coin("vault", 100n * C.COIN)];
  const p = C.plan(args({ coins }));
  assert.equal(p.inputs.length, 2);
  assert.equal(p.inputs.reduce((s, c) => s + c.value, 0n), p.outputs.reduce((s, o) => s + o.value, 0n) + p.fee);
  assert.ok(p.fee < C.COIN / 1000n);
  assert.throws(() => C.plan(args({ coins, to: { ...to, amount: 8n * C.COIN } })), /Not enough/);
  const all = C.plan(args({ coins, all: true }));
  assert.equal(all.outputs[0].value + all.fee, 7n * C.COIN);
  assert.equal(C.spendable(coins, "fast", 5099, new Set()).length, 3); // coinbase of 4600 spends in block 5100
  assert.equal(C.spendable(coins, "fast", 5098, new Set()).length, 2);
});

test("a gateway that lies about a coin is caught", async () => {
  const src = coin("fast", 3n * C.COIN);
  const made = { inputs: [src], outputs: [{ value: 7n * C.COIN, script: script("fast", 0) }] };
  const signed = await C.signTx({ ...made, shared: false }, async (t, s, h) => S.sign(t, key(t, 0), h));
  const b = C.hexToBytes(signed.hex), wit = 1 + 3 + 3309 + 3 + 1952;
  const raw = C.bytesToHex(C.concatBytes(b.slice(0, 4), b.slice(6, b.length - 4 - wit), b.slice(-4)));
  const good = { ...coin("fast", 7n * C.COIN), txid: signed.txid };
  C.checkCoins([good], { [signed.txid]: raw });
  assert.throws(() => C.checkCoins([{ ...good, value: 6n * C.COIN }], { [signed.txid]: raw }), /wrong data/);
  assert.throws(() => C.checkCoins([good], { [signed.txid]: raw.replace(/.$/, "1") }), /wrong data/);
  assert.throws(() => C.checkCoins([good], {}), /did not send/);
});

test("password lock", async () => {
  const k = await C.newLock("correct horse"), saved = C.lockWith({ words }, k);
  assert.ok(!JSON.stringify(saved).includes("abandon"));
  assert.equal((await C.unlock(saved, "correct horse")).state.words, words);
  await assert.rejects(C.unlock(saved, "wrong horse"), /Wrong password/);
});

test("words", () => {
  const w = C.newWords();
  assert.equal(w.split(" ").length, 24);
  assert.ok(C.wordsOk(C.cleanWords("  " + w.toUpperCase().replaceAll(" ", "\n"))));
  assert.ok(!C.wordsOk(w.split(" ").reverse().join(" ")));
});

test("payment links and salt files", () => {
  assert.deepEqual(C.parsePayment("quidcoin:qd1rabc?amount=1.5&label=Tea%20Stall"), { address: "qd1rabc", amount: "1.5", label: "Tea Stall", message: undefined });
  const salt = new Uint8Array(32).fill(5), t = C.saltFileText("a.txt", salt, "ff");
  assert.deepEqual(C.readSalt(t.replaceAll("\n", "\r\n")), salt);
  assert.equal(C.readSalt("salt: zz"), null);
});
