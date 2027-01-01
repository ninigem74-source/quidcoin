// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// Wallet rules without any screen code: keys, addresses, transactions, fees, messages.
// Everything here mirrors the node (src/script/pqsig.h, src/wallet/walletutil.cpp, src/consensus/quidtext.cpp).

import { sha256, sha512 } from "@noble/hashes/sha2";
import { hmac } from "@noble/hashes/hmac";
import { scryptAsync } from "@noble/hashes/scrypt";
import { bytesToHex, hexToBytes, concatBytes, utf8ToBytes } from "@noble/hashes/utils";
import { xchacha20poly1305 } from "@noble/ciphers/chacha";
import { HDKey } from "@scure/bip32";
import { generateMnemonic, mnemonicToSeedSync, validateMnemonic } from "@scure/bip39";
import { wordlist } from "@scure/bip39/wordlists/english";
import { bech32m, base64 } from "@scure/base";

export { bytesToHex, hexToBytes, concatBytes, utf8ToBytes, sha256, base64, wordlist };

export const COIN = 100_000_000n;
export const MATURITY = 500;
export const SIZES = { vault: { sig: 29792, pk: 64 }, fast: { sig: 3309, pk: 1952 } };
const FEE_RATE = 2n; // base units per virtual byte (the chain asks for at least 1)
const MAX_WEIGHT = 4_000_000;
const DUST = { vault: 30_000n, fast: 5_000n };

const CHAINS = {
  main: { hrp: "qd", fork5555: 5555, interval: 1_750_000, slowStart: 1000 },
  regtest: { hrp: "qdrt", fork5555: 800, interval: 150, slowStart: 0 },
};
export function chainParams(name, testFork) {
  const c = CHAINS[name];
  if (!c) throw new Error("This gateway is not on the Quidcoin chain.");
  return name === "main" ? c : { ...c, fork5555: testFork || 0x7fffffff };
}

const dsha = (b) => sha256(sha256(b));
export const equal = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);

// ---- keys ----

export const newWords = () => generateMnemonic(wordlist, 256);
export const cleanWords = (s) => s.toLowerCase().normalize("NFKD").replace(/[^a-z]+/g, " ").trim();
export const wordsOk = (s) => validateMnemonic(s, wordlist);

/** Secret for signing address number i: the same path as the desktop wallet (pq: 86h, mq: 84h).
 *  Fast: the 32-byte ML-DSA seed. Vault: SK.seed || SK.prf || PK.seed (96 bytes). */
export function deriver(words) {
  const root = HDKey.fromMasterSeed(mnemonicToSeedSync(words));
  const branch = { fast: root.derive("m/84'/0'/0'/0"), vault: root.derive("m/86'/0'/0'/0") };
  return (type, i) => {
    const k = branch[type].deriveChild(i).privateKey;
    if (type === "fast") return hmac(sha512, "Quidcoin/mldsa-hd", k).slice(0, 32);
    const tag = "Quidcoin/pq-hd";
    return concatBytes(hmac(sha512, tag, concatBytes(new Uint8Array([0]), k)), hmac(sha512, tag, concatBytes(new Uint8Array([1]), k)).slice(0, 32));
  };
}

export function scriptForPubkey(type, pk) {
  const tag = utf8ToBytes(type === "fast" ? "Quidcoin/mldsa-key" : "Quidcoin/pq-key");
  return concatBytes(new Uint8Array([type === "fast" ? 0x53 : 0x52, 32]), sha256(concatBytes(tag, pk)));
}
export const typeOfScript = (s) => (s.length === 34 && s[1] === 32 ? { 0x52: "vault", 0x53: "fast" }[s[0]] : undefined);

export function encodeAddress(script, hrp) {
  return bech32m.encode(hrp, [script[0] - 0x50, ...bech32m.toWords(script.slice(2))], false);
}
export function decodeAddress(text, hrp) {
  const bad = new Error("This is not a valid Quidcoin address. Check that you copied all of it.");
  let d;
  try { d = bech32m.decode(text, false); } catch { throw bad; }
  if (d.prefix !== hrp || (d.words[0] !== 2 && d.words[0] !== 3)) throw bad;
  let p;
  try { p = bech32m.fromWords(d.words.slice(1)); } catch { throw bad; }
  if (p.length !== 32) throw bad;
  return concatBytes(new Uint8Array([0x50 + d.words[0], 32]), p);
}

/** Reads an address or a payment link (quidcoin:qd1...?amount=1.5&label=...). */
export function parsePayment(text) {
  const t = text.trim();
  if (!/^quidcoin:/i.test(t)) return { address: t };
  const [address, q] = t.slice(9).replace(/^\/\//, "").split("?");
  const p = new URLSearchParams((q || "").replace(/\+/g, "%2B"));
  return { address, amount: p.get("amount") || undefined, label: p.get("label") || undefined, message: p.get("message") || undefined };
}

// ---- amounts ----

export function parseAmount(s) {
  const m = /^(\d{1,9})?(?:\.(\d{1,8}))?$/.exec(s.trim());
  if (!m || (!m[1] && !m[2])) throw new Error("Write the amount like 2.5 (at most 8 digits after the dot).");
  const v = BigInt(m[1] || 0) * COIN + BigInt((m[2] || "").padEnd(8, "0"));
  if (v <= 0n) throw new Error("The amount must be more than 0.");
  return v;
}
export function formatAmount(v) {
  const neg = v < 0n, a = neg ? -v : v;
  const f = (a % COIN).toString().padStart(8, "0").replace(/0{1,6}$/, "");
  return (neg ? "-" : "") + (a / COIN).toString() + "." + f;
}

// ---- fees ----

export function subsidy(height, c) {
  const full = (37_000_000n * COIN) / 1_750_000n;
  if (height < c.slowStart) return (full * BigInt(height)) / BigInt(c.slowStart);
  let v = full;
  for (let i = Math.floor((height - c.slowStart / 2) / c.interval); i > 0 && v > 0n; --i) v = (v * 2n) / 3n;
  return v;
}
/** Fee for data (OP_RETURN script bytes) in a block of this height. */
export function dataFee(bytes, height, c) {
  if (!bytes) return 0n;
  const third = subsidy(height, c) / 3n;
  if (height >= c.fork5555) return (BigInt(Math.ceil(bytes / 100)) * third) / 100n;
  return BigInt(Math.ceil(bytes / 10_000)) * third;
}

// ---- transactions ----

function le(n, size) {
  const b = new Uint8Array(size);
  let v = BigInt(n);
  for (let i = 0; i < size; ++i, v >>= 8n) b[i] = Number(v & 255n);
  return b;
}
function varint(n) {
  if (n < 0xfd) return new Uint8Array([n]);
  if (n <= 0xffff) return concatBytes(new Uint8Array([0xfd]), le(n, 2));
  return concatBytes(new Uint8Array([0xfe]), le(n, 4));
}
const varbytes = (b) => concatBytes(varint(b.length), b);
const txidBytes = (hex) => hexToBytes(hex).reverse();
const SEQ = 0xfffffffd;

const serOutpoint = (i) => concatBytes(txidBytes(i.txid), le(i.n, 4));
const serOut = (o) => concatBytes(le(o.value, 8), varbytes(o.script));
const serBase = (tx) => [
  concatBytes(varint(tx.inputs.length), ...tx.inputs.map((i) => concatBytes(serOutpoint(i), new Uint8Array([0]), le(SEQ, 4)))),
  concatBytes(varint(tx.outputs.length), ...tx.outputs.map(serOut)),
];

export function serialize(tx) {
  const wit = tx.inputs.map((i) => concatBytes(varint(i.witness.length), ...i.witness.map(varbytes)));
  return concatBytes(le(2, 4), new Uint8Array([0, 1]), ...serBase(tx), ...wit, le(0, 4));
}
export const txid = (tx) => bytesToHex(dsha(concatBytes(le(2, 4), ...serBase(tx), le(0, 4))).reverse());

/** BIP143 SIGHASH_ALL digest for input k (scriptCode = the locking script). */
export function sighashes(tx) {
  const prevouts = dsha(concatBytes(...tx.inputs.map(serOutpoint)));
  const seqs = dsha(concatBytes(...tx.inputs.map(() => le(SEQ, 4))));
  const outs = dsha(concatBytes(...tx.outputs.map(serOut)));
  return (k) => {
    const i = tx.inputs[k];
    return dsha(concatBytes(le(2, 4), prevouts, seqs, serOutpoint(i), varbytes(i.script), le(i.value, 8), le(SEQ, 4), outs, le(0, 4), le(1, 4)));
  };
}

/** Which inputs need their own signature. From block 5555 on, coins of one address share one signature. */
export function signPlan(inputs, shared) {
  const first = new Map();
  return inputs.map((c, k) => {
    const key = bytesToHex(c.script);
    if (shared && k <= 0xffff && first.has(key)) return first.get(key);
    first.set(key, k);
    return -1;
  });
}

function weigh(tx, shared) {
  const base = 8 + serBase(tx).reduce((n, b) => n + b.length, 0);
  let wit = 2;
  signPlan(tx.inputs, shared).forEach((ref, k) => {
    const s = SIZES[typeOfScript(tx.inputs[k].script)];
    wit += ref >= 0 ? 4 : 1 + 3 + s.sig + (s.pk < 0xfd ? 1 : 3) + s.pk;
  });
  return base * 4 + wit;
}
const sizeFee = (weight) => BigInt(Math.ceil(weight / 4)) * FEE_RATE;

/** Most coins one payment may join (before block 5555 each coin needs its own signature). */
export const maxInputs = (type, shared) => (shared ? 1000 : type === "vault" ? 30 : 300);

/** Coins that can be spent in the next block. `own` = ids of unconfirmed payments made by this wallet. */
export function spendable(coins, type, tip, own) {
  return coins.filter((c) => typeOfScript(c.script) === type &&
    (c.height < 0 ? own.has(c.txid) : !c.coinbase || tip + 1 - c.height >= MATURITY));
}

/**
 * Plans a payment. to: {script, amount} or null, all: send everything, data: bytes for the chain or null.
 * Returns {inputs, outputs, fee, dataFee, change, shared}; throws an Error with a plain message.
 */
export function plan({ coins, type, tip, own, chain, to, all, data }) {
  // Nodes accept shared signatures once block 5555 itself is there, one block later than the other rules.
  const height = tip + 1, shared = tip >= chain.fork5555;
  const usable = spendable(coins, type, tip, own).sort((a, b) => (a.value < b.value ? 1 : a.value > b.value ? -1 : 0));
  if (!usable.length) throw new Error("There are no coins ready to spend here yet.");
  const outputs = [];
  let dfee = 0n;
  if (data) {
    if (data.length !== 32) throw new Error("A fingerprint has 32 bytes.");
    const script = concatBytes(new Uint8Array([0x6a, 32]), data);
    outputs.push({ value: 0n, script });
    dfee = dataFee(script.length, height, chain);
  }
  const limit = maxInputs(type, shared);
  if (to) {
    outputs.unshift({ value: all ? 0n : to.amount, script: to.script });
    if (!all && to.amount < DUST[typeOfScript(to.script)]) throw new Error("This amount is too small to send.");
  }
  if (all) {
    const inputs = usable.slice(0, limit);
    const fee = sizeFee(weigh({ inputs, outputs }, shared)) + dfee;
    const amount = inputs.reduce((s, c) => s + c.value, 0n) - fee;
    if (amount < DUST[typeOfScript(to.script)]) throw new Error("There is not enough to pay the fee.");
    outputs[0].value = amount;
    return { inputs, outputs, fee, dataFee: dfee, change: 0n, shared, left: usable.length - inputs.length };
  }
  const inputs = [];
  let sum = 0n;
  const need = (to ? to.amount : 0n) + dfee;
  for (const c of usable) {
    if (inputs.length >= limit) throw new Error(`This needs more than ${limit} coins at once. Send a smaller amount, in parts.`);
    inputs.push(c);
    sum += c.value;
    if (sum < need) continue;
    const changeScript = inputs[0].script;
    const withChange = [...outputs, { value: 0n, script: changeScript }];
    const w = weigh({ inputs, outputs: withChange }, shared);
    if (w > MAX_WEIGHT) throw new Error("This payment is too big. Send a smaller amount, in parts.");
    const fee = sizeFee(w);
    const change = sum - need - fee;
    if (change >= DUST[type]) {
      withChange[withChange.length - 1].value = change;
      return { inputs, outputs: withChange, fee: fee + dfee, dataFee: dfee, change, shared, left: 0 };
    }
    if (outputs.length && to && sum - need >= sizeFee(weigh({ inputs, outputs }, shared))) {
      return { inputs, outputs, fee: sum - need + dfee, dataFee: dfee, change: 0n, shared, left: 0 };
    }
  }
  throw new Error(`Not enough coins: this needs ${formatAmount(need)} QDC plus a small fee, and ${formatAmount(sum)} QDC is ready to spend.`);
}

/** Reads the outputs of a transaction given without signatures, after checking it really has this id. */
export function readPrevTx(id, raw) {
  if (bytesToHex(dsha(raw).reverse()) !== id) throw new Error("The gateway sent wrong data about your coins. Do not use this gateway.");
  let p = 4;
  const num = (n) => { let v = 0n; for (let i = n - 1; i >= 0; --i) v = (v << 8n) | BigInt(raw[p + i]); p += n; return v; };
  const vi = () => { const c = raw[p++]; return c < 0xfd ? c : Number(num(c === 0xfd ? 2 : c === 0xfe ? 4 : 8)); };
  for (let i = vi(); i > 0; --i) { p += 36; const l = vi(); p += l + 4; }
  const out = [];
  for (let i = vi(); i > 0; --i) { const value = num(8), l = vi(); out.push({ value, script: raw.slice(p, p + l) }); p += l; }
  return out;
}

/** The amounts come from the gateway. A false amount could make the wallet pay a huge fee without
 *  noticing (one shared signature does not cover every amount), so each coin is checked against the
 *  transaction that made it, and that transaction against its id. */
export function checkCoins(inputs, prev) {
  const cache = new Map();
  for (const c of inputs) {
    if (!cache.has(c.txid)) {
      if (!prev[c.txid]) throw new Error("The gateway did not send the data needed to check your coins.");
      cache.set(c.txid, readPrevTx(c.txid, hexToBytes(prev[c.txid])));
    }
    const o = cache.get(c.txid)[c.n];
    if (!o || o.value !== c.value || !equal(o.script, c.script)) throw new Error("The gateway sent wrong data about your coins. Do not use this gateway.");
  }
}

/** Signs a planned payment. sign(type, scriptHex, hash) -> Promise<{sig, pk}>. */
export async function signTx(p, sign) {
  const tx = { inputs: p.inputs.map((c) => ({ ...c, witness: [] })), outputs: p.outputs };
  const hash = sighashes(tx);
  await Promise.all(signPlan(tx.inputs, p.shared).map(async (ref, k) => {
    const i = tx.inputs[k];
    if (ref >= 0) { i.witness = [le(ref, 2)]; return; }
    const { sig, pk } = await sign(typeOfScript(i.script), bytesToHex(i.script), hash(k));
    i.witness = [sig, pk];
  }));
  return { hex: bytesToHex(serialize(tx)), txid: txid(tx) };
}

// ---- messages ----

export function messageHash(text) {
  return dsha(concatBytes(varbytes(utf8ToBytes("Quidcoin Signed Message:\n")), varbytes(utf8ToBytes(text))));
}
export function splitMessageSig(script, b64) {
  const s = SIZES[typeOfScript(script)];
  let blob;
  try { blob = base64.decode(b64.replace(/\s+/g, "")); } catch { return null; }
  if (blob.length !== s.pk + s.sig) return null;
  const pk = blob.slice(0, s.pk);
  return equal(scriptForPubkey(typeOfScript(script), pk), script) ? { pk, sig: blob.slice(s.pk) } : null;
}

// ---- file fingerprints ----

export async function hashFile(file, salt, progress) {
  const h = sha256.create();
  if (salt) h.update(salt);
  const step = 4 << 20;
  for (let o = 0; o < file.size; o += step) {
    h.update(new Uint8Array(await file.slice(o, o + step).arrayBuffer()));
    progress?.(Math.min(100, Math.round(((o + step) * 100) / file.size)));
  }
  return h.digest();
}
/** Same text as the desktop wallet and the stampfile command write. */
export function saltFileText(name, salt, fp, id) {
  return "Quidcoin private timestamp - SECRET SALT. Keep this file with your file.\n" +
    "Anyone with your file AND this salt can check the stamp. Without this salt it can never be proved.\n" +
    `file: ${name}\nsalt: ${bytesToHex(salt)}\nfingerprint: ${fp}\n` +
    "rule: fingerprint = SHA-256 of the 32 salt bytes followed by the file bytes\n" + (id ? `txid: ${id}\n` : "");
}
export function readSalt(text) {
  const m = /^\s*salt:\s*([0-9a-fA-F]{64})\s*$/m.exec(text);
  return m ? hexToBytes(m[1].toLowerCase()) : null;
}

// ---- the saved wallet: locked with the password ----

const SCRYPT = { N: 2 ** 17, r: 8, p: 1, dkLen: 32, maxmem: 2 ** 28 };
const stretch = (password, salt) => scryptAsync(utf8ToBytes(password.normalize("NFKC")), salt, SCRYPT);
export async function newLock(password) {
  const salt = crypto.getRandomValues(new Uint8Array(16));
  return { key: await stretch(password, salt), salt };
}
export function lockWith(obj, { key, salt }) {
  const nonce = crypto.getRandomValues(new Uint8Array(24));
  const box = xchacha20poly1305(key, nonce).encrypt(utf8ToBytes(JSON.stringify(obj)));
  return { v: 1, salt: bytesToHex(salt), nonce: bytesToHex(nonce), box: base64.encode(box) };
}
export async function unlock(saved, password) {
  const salt = hexToBytes(saved.salt);
  const key = await stretch(password, salt);
  let plain;
  try { plain = xchacha20poly1305(key, hexToBytes(saved.nonce)).decrypt(base64.decode(saved.box)); } catch { throw new Error("Wrong password."); }
  return { state: JSON.parse(new TextDecoder().decode(plain)), lockKey: { key, salt } };
}
