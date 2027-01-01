// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

import qrcode from "qrcode-generator";
import * as C from "./core.js";
import wasmBytes from "../crypto/quid.wasm";
import workerCode from "worker-code";

const $ = (id) => document.getElementById(id);
const STORE = "quidcoin-web-wallet", GATEWAY = "quidcoin-web-gateway";
const GAP = 20, IDLE_MS = 15 * 60_000;

/** Builds page elements. Text always goes in as text, never as HTML. */
function h(tag, props = {}, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (v === undefined || v === false) continue;
    if (k.startsWith("on")) e[k] = v;
    else if (k in e && k !== "list") e[k] = v;
    else e.setAttribute(k, v);
  }
  e.append(...kids.flat().filter((x) => x !== undefined && x !== null && x !== false));
  return e;
}
const show = (el, ...kids) => el.replaceChildren(...kids.flat().filter(Boolean));
const field = (label, input) => h("label", {}, h("span", {}, label), input);
const check = (input, ...text) => h("label", { className: "row" }, input, h("span", {}, ...text));
const note = (...t) => h("p", { className: "note" }, ...t);
const btns = (...b) => h("div", { className: "btns" }, ...b);

/** A button that runs an async job, stays disabled meanwhile and shows any error in `out`. */
function job(label, out, fn, className) {
  const b = h("button", { type: "button", className }, label);
  b.onclick = async () => {
    b.disabled = true;
    show(out);
    try { await fn(); } catch (e) { show(out, h("p", { className: "bad", role: "alert" }, e.message)); }
    b.disabled = false;
  };
  return b;
}
function copyButton(text) {
  const b = h("button", { type: "button", className: "alt" }, "Copy");
  b.onclick = async () => {
    try { await navigator.clipboard.writeText(text()); } catch {
      const t = h("textarea", { value: text() });
      document.body.append(t); t.select(); document.execCommand("copy"); t.remove();
    }
    b.textContent = "Copied";
    setTimeout(() => { b.textContent = "Copy"; }, 1500);
  };
  return b;
}
function download(name, text) {
  const a = h("a", { href: URL.createObjectURL(new Blob([text], { type: "text/plain" })), download: name });
  document.body.append(a); a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
}

// ---- background signers ----

const workers = [];
let jobId = 0;
function startWorker() {
  const w = new Worker(URL.createObjectURL(new Blob([workerCode], { type: "text/javascript" })));
  const waiting = new Map();
  w.onmessage = ({ data }) => {
    const p = waiting.get(data.id);
    waiting.delete(data.id);
    data.err ? p.no(new Error(data.err)) : p.yes(data.ok);
  };
  w.onerror = () => { for (const p of waiting.values()) p.no(new Error("The signing code could not start in this browser.")); waiting.clear(); };
  const me = { waiting, run: (op, ...args) => new Promise((yes, no) => { waiting.set(++jobId, { yes, no }); w.postMessage({ id: jobId, op, args }); }) };
  me.run("init", wasmBytes).catch(() => {});
  return me;
}
function crypt(op, ...args) {
  let w = workers.find((x) => x.waiting.size === 0);
  if (!w && workers.length < Math.min(4, navigator.hardwareConcurrency || 2)) workers.push((w = startWorker()));
  w ||= workers.reduce((a, b) => (a.waiting.size <= b.waiting.size ? a : b));
  return w.run(op, ...args);
}

// ---- gateway ----

let gateway = "", info = null, chain = C.chainParams("main"), chainName = "main";
const ownOrigin = /^https?:$/.test(location.protocol) ? location.origin : "http://127.0.0.1:27390";
let chosen = false; // the gateway is settled: saved by the user, or found
let shared = false; // found in the list of the site this page came from
let gatewayField = null;
try { gateway = localStorage.getItem(GATEWAY) || ""; } catch { /* no storage */ }
if (gateway) chosen = true; else gateway = ownOrigin;

/** A site without its own gateway has a file gateway.json next to this page: {"gateways": ["https://..."]}. */
async function findGateway() {
  let list = [];
  if (/^https?:$/.test(location.protocol)) {
    try {
      const r = await fetch("gateway.json", { cache: "no-store", credentials: "omit", signal: AbortSignal.timeout(15_000) });
      if (r.ok) list = (await r.json()).gateways.filter((u) => /^https?:\/\/[^/]+$/.test(u));
    } catch { /* no list: the page's own address is the gateway */ }
  }
  if (chosen) return; // set by hand meanwhile
  shared = list.length > 0;
  for (const u of list) {
    try { if ((await call("info", null, u)).name !== "quidcoin-gateway") continue; } catch { continue; }
    if (chosen) return;
    gateway = u; chosen = true;
    break;
  }
  if (!shared) chosen = true; else if (!chosen) gateway = list[0];
  if (gatewayField) gatewayField.value = gateway;
}

async function call(path, body, base = gateway) {
  let r;
  try {
    r = await fetch(base + "/api/" + path, {
      method: body ? "POST" : "GET", cache: "no-store", credentials: "omit", signal: AbortSignal.timeout(body ? 90_000 : 15_000),
      ...(body && { headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) }),
    });
  } catch { throw new Error(shared && base === gateway ? "The shared gateway is offline now. Your coins are safe in the chain. Try again later, or use your own node." : "The gateway does not answer. Is it running?"); }
  let j;
  try { j = await r.json(); } catch { throw new Error("This address is not a Quidcoin gateway."); }
  if (!r.ok) throw Object.assign(new Error(friendly(j.error || "The gateway refused.")), { refused: r.status !== 502 });
  return j;
}
function friendly(m) {
  if (/mempool-conflict|missingorspent|txn-already|replacement/i.test(m)) return "These coins were already used by another payment. Wait for the next block and try again. (" + m + ")";
  if (/bad-txns-text-fee|fee-too-low|min fee not met|min relay fee/i.test(m)) return "The fee is too low right now. Wait for the next block and try again. (" + m + ")";
  return m;
}

// ---- wallet in memory ----

let state = null, lockKey = null, derive = null; // state: {words, addrs: {fast: [scriptHex], vault: [...]}, own: [txid]}
let wallet = null; // last answer about our coins
let tab = "Wallet", idleTimer, shown = "";

const save = () => localStorage.setItem(STORE, JSON.stringify(C.lockWith(state, lockKey)));
const allScripts = () => [...state.addrs.fast, ...state.addrs.vault];
const addr = (script) => C.encodeAddress(typeof script === "string" ? C.hexToBytes(script) : script, chain.hrp);
const makeScript = async (type, i) => C.bytesToHex(C.scriptForPubkey(type, await crypt("pubkey", type, derive(type, i))));
async function newAddress(type) {
  const s = await makeScript(type, state.addrs[type].length);
  state.addrs[type].push(s);
  save();
  return s;
}
function lockNow() {
  state = lockKey = derive = wallet = null;
  shown = "";
  clearTimeout(idleTimer);
  start();
}
function awake() {
  if (!state) return;
  clearTimeout(idleTimer);
  idleTimer = setTimeout(lockNow, IDLE_MS);
}
for (const ev of ["pointerdown", "keydown"]) addEventListener(ev, awake, { passive: true });

async function askCoins(scripts) {
  const parts = [];
  for (let i = 0; i < scripts.length; i += 400) parts.push(await call("coins", { addresses: scripts.slice(i, i + 400).map(addr) }));
  return parts;
}
// Coins this page just spent. The gateway needs some seconds to list them as spent; until then a second payment
// must not pick them again, because it would replace the first one.
const justSpent = new Map(); // "txid:n" -> time
const coinId = (c) => `${c.txid}:${c.n}`;
function unspent() {
  const old = Date.now() - 120_000;
  return wallet.coins.filter((c) => !(justSpent.get(coinId(c)) > old));
}
let refreshing = null;
let again = false; // asked while one was running: that one may have started before the wallet was opened
function refresh() {
  if (refreshing) again = true;
  else refreshing = refreshOnce().finally(() => { refreshing = null; if (again) { again = false; refresh(); } });
  return refreshing;
}
async function refreshOnce() {
  try {
    if (!chosen) await findGateway();
    info = await call("info");
    chain = C.chainParams(info.chain || "main", info.testFork);
    chainName = info.chain || "main";
    if (!info.synced) $("net").textContent = info.target ? `Gateway is reading the chain: block ${info.height} of ${info.target}` : "Gateway is waiting for its node…";
    else $("net").textContent = `Connected · block ${info.height}${chainName === "main" ? "" : " · TEST CHAIN"}`;
    if (state && info.synced) {
      const mine = new Set(allScripts());
      const parts = await askCoins([...mine]);
      if (!state) return;
      const merged = new Map();
      for (const p of parts) for (const e of p.history) {
        const o = merged.get(e.txid);
        merged.set(e.txid, { ...e, delta: BigInt(e.delta) + (o ? o.delta : 0n) });
      }
      wallet = {
        tip: Math.min(...parts.map((p) => p.height)),
        more: parts.reduce((n, p) => n + p.moreCoins, 0),
        coins: parts.flatMap((p) => p.coins).filter((c) => mine.has(c.script)).map((c) => ({ ...c, value: BigInt(c.value), script: C.hexToBytes(c.script) })),
        history: [...merged.values()].sort((a, b) => (b.height < 0 ? 1e12 : b.height) - (a.height < 0 ? 1e12 : a.height)),
      };
      const listed = new Set(wallet.coins.map(coinId));
      for (const id of justSpent.keys()) if (!listed.has(id)) justSpent.delete(id);
      const now = JSON.stringify([wallet.tip, wallet.history], (_, v) => (typeof v === "bigint" ? String(v) : v));
      if (tab === "Wallet" && now !== shown) render();
      shown = now;
    }
  } catch (e) {
    info = null;
    $("net").textContent = "Not connected: " + e.message;
  }
}
const ready = (type) => (wallet ? C.spendable(unspent(), type, wallet.tip, new Set(state.own)).reduce((s, c) => s + c.value, 0n) : 0n);
const online = () => { if (!info?.synced || !wallet) throw new Error("Not connected to a gateway yet. Look at the top right."); };

/** Checks, signs and sends a planned payment. */
async function pay(p, status) {
  status("Checking your coins…");
  const ids = [...new Set(p.inputs.map((c) => c.txid))], prev = {};
  while (ids.some((i) => !prev[i])) {
    const got = (await call("prevtx", { txids: ids.filter((i) => !prev[i]).slice(0, 100) })).txs;
    if (!Object.keys(got).length) throw new Error("The gateway did not send the data needed to check your coins.");
    Object.assign(prev, got);
  }
  C.checkCoins(p.inputs, prev);
  let done = 0;
  const total = C.signPlan(p.inputs, p.shared).filter((r) => r < 0).length;
  status("Signing…");
  const tx = await C.signTx(p, async (type, script, hash) => {
    const i = state.addrs[type].indexOf(script);
    const r = await crypt("sign", type, derive(type, i), hash);
    status(`Signing… ${++done} of ${total}`);
    return r;
  });
  status("Sending…");
  state.own = [tx.txid, ...state.own].slice(0, 100);
  save();
  if (p.inputs.some((c) => justSpent.has(coinId(c)))) throw new Error("These coins were just used by another payment. Go back and try again.");
  for (const c of p.inputs) justSpent.set(coinId(c), Date.now());
  let sent;
  try { sent = await call("send", { hex: tx.hex }); } catch (e) {
    if (e.refused) for (const c of p.inputs) justSpent.delete(coinId(c)); // without an answer it may have been sent
    throw e;
  }
  if (sent.txid !== tx.txid) throw new Error("The gateway answered with another transaction id. Do not send again before checking your balance.");
  setTimeout(refresh, 1500);
  return tx.txid;
}

// ---- screens before the wallet is open ----

const app = $("app");
function passwordFields() {
  const a = h("input", { type: "password", autocomplete: "new-password" }), b = h("input", { type: "password", autocomplete: "new-password" });
  return {
    els: [field("Choose a password for this browser (at least 8 characters)", a), field("Password again", b)],
    get() {
      if (a.value.length < 8) throw new Error("The password needs at least 8 characters.");
      if (a.value !== b.value) throw new Error("The two passwords are not the same.");
      return a.value;
    },
  };
}
async function openNew(words, password, addrs) {
  derive = C.deriver(words);
  state = { words, addrs: addrs || { fast: [], vault: [] }, own: [] };
  lockKey = await C.newLock(password);
  if (!addrs) { state.addrs.fast.push(await makeScript("fast", 0)); state.addrs.vault.push(await makeScript("vault", 0)); }
  save();
  wallet = null; shown = "";
  tab = "Wallet"; awake(); render(); refresh();
}

function start() {
  let saved;
  try { saved = JSON.parse(localStorage.getItem(STORE)); } catch { saved = null; }
  const out = h("div");
  if (saved) {
    const pw = h("input", { type: "password", autocomplete: "current-password" });
    const open = job("Open wallet", out, async () => {
      show(out, note("Opening…"));
      const r = await C.unlock(saved, pw.value);
      state = r.state; lockKey = r.lockKey; derive = C.deriver(state.words);
      tab = "Wallet"; awake(); render(); refresh();
    });
    pw.onkeydown = (e) => { if (e.key === "Enter") open.click(); };
    show(app, h("h2", {}, "Open your wallet"), h("div", { className: "box" }, field("Password", pw), btns(open), out),
      note("Forgot the password? "), btns(h("button", { className: "alt", onclick: restoreScreen }, "Restore with my 24 words")));
    pw.focus();
    return;
  }
  show(app, h("h2", {}, "Your own Quidcoin wallet, in this browser"),
    h("div", { className: "box" },
      h("p", {}, "Your keys are made here and never leave this browser. Nobody else can see them, and nobody can bring them back if you lose them."),
      btns(h("button", { onclick: createScreen }, "Create a new wallet"), h("button", { className: "alt", onclick: restoreScreen }, "Restore with 24 words"))),
    note("This is a test version. Use small amounts only."), miningNote(), settingsGateway());
}

const miningNote = () => h("p", { className: "note" }, "Want to mine? A browser is very slow at it, so this page does not mine. ",
  h("a", { href: "https://github.com/ninigem74-source/quidcoin#readme", target: "_blank", rel: "noopener noreferrer" }, "Quidcoin Wallet"), " mines much faster, and it already has the node and Tor inside.");

function createScreen() {
  const words = C.newWords(), list = words.split(" "), out = h("div");
  const next = () => {
    const ask = [];
    while (ask.length < 3) { const i = crypto.getRandomValues(new Uint8Array(1))[0] % 24; if (!ask.includes(i)) ask.push(i); }
    ask.sort((a, b) => a - b);
    const ins = ask.map(() => h("input", { type: "text", autocomplete: "off", autocapitalize: "none", spellcheck: false }));
    const pw = passwordFields();
    show(app, h("h2", {}, "Check your words, choose a password"), h("div", { className: "box" },
      ask.map((n, k) => field(`Word number ${n + 1}`, ins[k])), pw.els,
      btns(job("Create wallet", out, async () => {
        if (ask.some((n, k) => ins[k].value.trim().toLowerCase() !== list[n])) throw new Error("One of the words is not right. Look at your paper again.");
        const p = pw.get();
        show(out, note("Making your wallet…"));
        await openNew(words, p);
      }), h("button", { className: "alt", onclick: () => page() }, "Show the words again")), out));
  };
  const page = () => show(app, h("h2", {}, "Write down these 24 words"), h("div", { className: "box" },
    h("p", {}, "Write them on paper, in this order. These words ARE your coins: anyone who has them can take the coins, and without them a lost browser means lost coins. No photo, no chat, no email."),
    h("ol", { className: "words" }, list.map((w, i) => h("li", {}, h("i", {}, String(i + 1)), w))),
    btns(h("button", { onclick: next }, "I wrote them down"), h("button", { className: "alt", onclick: start }, "Back"))));
  page();
}

function restoreScreen() {
  const t = h("textarea", { autocomplete: "off", autocapitalize: "none", spellcheck: false }), pw = passwordFields(), out = h("div");
  let has;
  try { has = localStorage.getItem(STORE); } catch { /* no storage */ }
  show(app, h("h2", {}, "Restore a wallet"), h("div", { className: "box" }, field("Your 24 words, in order", t), pw.els,
    has && h("p", { className: "bad" }, "This replaces the wallet that is saved in this browser now. Without its own 24 words, that one is gone."),
    btns(job("Restore", out, async () => {
      const words = C.cleanWords(t.value);
      if (!C.wordsOk(words)) throw new Error("These words are not right. Check the spelling, the order, and that there are 24.");
      const p = pw.get();
      if (!info?.synced) { await refresh(); if (!info?.synced) throw new Error("Connect to a gateway first, so your addresses can be found."); }
      derive = C.deriver(words);
      const addrs = { fast: [], vault: [] };
      for (const type of ["fast", "vault"]) {
        let used = 0;
        for (let from = 0; from < used + GAP; from = addrs[type].length) {
          show(out, note(`Looking for your ${type === "fast" ? "Fast" : "Vault"} addresses… ${from}`));
          const batch = await Promise.all(Array.from({ length: GAP }, (_, k) => makeScript(type, from + k)));
          addrs[type].push(...batch);
          const u = new Set((await askCoins(batch)).flatMap((r) => r.used));
          batch.forEach((s, k) => { if (u.has(s)) used = from + k + 1; });
        }
        addrs[type].length = Math.max(1, used);
      }
      await openNew(words, p, addrs);
    }), h("button", { className: "alt", onclick: start }, "Back")), out));
}

// ---- the open wallet ----

const TABS = { Wallet: walletTab, Receive: receiveTab, Send: sendTab, "Sign a message": signTab, "Stamp a file": stampTab, Settings: settingsTab };
function render() {
  if (!state) return start();
  show(app, h("nav", {}, Object.keys(TABS).map((t) => h("button", { type: "button", "aria-current": t === tab ? "page" : undefined, onclick: () => { tab = t; render(); } }, t)),
    h("button", { type: "button", onclick: lockNow }, "Lock")), TABS[tab]());
}

function walletTab() {
  if (!wallet) return h("div", { className: "box" }, note("Reading your coins from the gateway…"));
  const sum = (f) => wallet.coins.filter(f).reduce((s, c) => s + c.value, 0n);
  const row = (name, v) => h("tr", {}, h("td", {}, name), h("td", { className: "num" }, C.formatAmount(v) + " QDC"));
  const all = sum(() => true), fast = ready("fast"), vault = ready("vault");
  return [
    h("div", { className: "box" }, h("div", { className: "big" }, C.formatAmount(all) + " QDC"),
      h("table", {}, row("Fast, ready to spend", fast), row("Vault, ready to spend", vault), all > fast + vault && row("Waiting for blocks", all - fast - vault)),
      wallet.more > 0 && note(`${wallet.more} very small coins are not shown.`)),
    h("h2", {}, "Payments"),
    h("div", { className: "box" }, wallet.history.length ? h("table", {}, wallet.history.slice(0, 50).map((e) => h("tr", {},
      h("td", {}, h("details", {}, h("summary", {}, e.height < 0 ? "Waiting for a block" : `${new Date(e.time * 1000).toLocaleString()} · block ${e.height}`), h("div", { className: "note mono" }, "Transaction id: " + e.txid))),
      h("td", { className: "num " + (e.delta >= 0n ? "ok" : "") }, (e.delta > 0n ? "+" : "") + C.formatAmount(e.delta)))))
      : note("Nothing yet. Open Receive to get your address.")),
  ];
}

const KIND = { fast: "Fast (everyday, qd1r)", vault: "Vault (savings, qd1z)" };
const typeSelect = (withBalance) => h("select", {}, ["fast", "vault"].map((t) => h("option", { value: t }, KIND[t] + (withBalance ? ` · ${C.formatAmount(ready(t))} QDC ready` : ""))));

function receiveTab() {
  const type = typeSelect(false), pick = h("select"), view = h("div"), out = h("div");
  const amount = h("input", { type: "text", inputMode: "decimal", placeholder: "optional" });
  let script;
  const draw = () => {
    const a = addr(script);
    let link = a;
    show(out);
    if (amount.value.trim()) {
      try { link = `quidcoin:${a}?amount=${C.formatAmount(C.parseAmount(amount.value))}`; } catch (e) { show(out, h("p", { className: "bad" }, e.message)); }
    }
    const qr = qrcode(0, "M");
    qr.addData(link); qr.make();
    const n = qr.getModuleCount(), s = 5, cv = h("canvas", { width: (n + 8) * s, height: (n + 8) * s, role: "img", "aria-label": "QR code of the address" }), g = cv.getContext("2d");
    g.fillStyle = "#fff"; g.fillRect(0, 0, cv.width, cv.height); g.fillStyle = "#000";
    for (let y = 0; y < n; ++y) for (let x = 0; x < n; ++x) if (qr.isDark(y, x)) g.fillRect((x + 4) * s, (y + 4) * s, s, s);
    show(view, cv, h("p", { className: "mono" }, link), btns(copyButton(() => link)));
  };
  const fill = () => {
    const l = state.addrs[type.value];
    show(pick, l.map((s, i) => h("option", { value: s }, `${i + 1}: ${addr(s).slice(0, 14)}…${addr(s).slice(-6)}`)));
    pick.value = script = l[l.length - 1];
    draw();
  };
  type.onchange = fill; pick.onchange = () => { script = pick.value; draw(); }; amount.oninput = draw;
  fill();
  return h("div", { className: "box" }, field("Kind of address", type), note("Fast is for daily use and small fees. Vault uses the most careful signature and is for savings."),
    field("Address", pick), field("Ask for an amount (QDC)", amount), view, out,
    btns(job("New address", out, async () => { await newAddress(type.value); fill(); refresh(); }, "alt")));
}

function sendTab() {
  const from = typeSelect(true), to = h("input", { type: "text", spellcheck: false, autocomplete: "off", placeholder: "qd1…" });
  const amount = h("input", { type: "text", inputMode: "decimal", placeholder: "2.5" }), all = h("input", { type: "checkbox" });
  const out = h("div"), box = h("div", { className: "box" });
  all.onchange = () => { amount.disabled = all.checked; };
  to.onchange = () => { const p = C.parsePayment(to.value); if (p.amount) amount.value = p.amount; to.value = p.address; };
  const form = () => show(box, field("Pay from", from), field("To (address or payment link)", to), field("Amount (QDC)", amount),
    check(all, "Send everything from here"), btns(job("Next", out, async () => {
      online();
      to.onchange();
      const script = C.decodeAddress(to.value.trim(), chain.hrp);
      const p = C.plan({ coins: unspent(), type: from.value, tip: wallet.tip, own: new Set(state.own), chain, to: { script, amount: all.checked ? 0n : C.parseAmount(amount.value) }, all: all.checked });
      confirm(p, script);
    })), out);
  const confirm = (p, script) => {
    const st = h("div", { role: "status" });
    const row = (a, b, c) => h("tr", {}, h("td", {}, a), h("td", { className: c }, b));
    const back = h("button", { className: "alt", onclick: form }, "Back");
    show(box, h("h3", {}, "Check before you send"), h("table", {},
      row("To", addr(script), "mono"), row("Amount", C.formatAmount(p.outputs[0].value) + " QDC", "num"), row("Fee", C.formatAmount(p.fee) + " QDC", "num"),
      row("From", KIND[from.value])),
      p.left > 0 && note(`${p.left} smaller coins stay behind; send again for those.`),
      from.value === "vault" && !p.shared && p.inputs.length > 2 && note(`This joins ${p.inputs.length} Vault coins and signs each one, so it takes a while. From block ${chain.fork5555} one signature is enough.`),
      note("A payment can't be undone."),
      btns(job("Send now", st, async () => {
        back.disabled = true;
        try {
          const id = await pay(p, (t) => show(st, note(t)));
          show(box, h("h3", { className: "ok" }, "Sent"), note("Transaction id. It is final after some blocks (about 5 minutes each)."), h("p", { className: "mono" }, id),
            btns(copyButton(() => id), h("button", { className: "alt", onclick: () => { to.value = amount.value = ""; render(); } }, "Send another")));
        } finally { back.disabled = false; }
      }), back), st);
  };
  form();
  return box;
}

function signTab() {
  const list = [...state.addrs.fast, ...state.addrs.vault];
  const who = h("select", {}, list.map((s) => h("option", { value: s }, addr(s)))), msg = h("textarea"), res = h("div"), out = h("div");
  const vAddr = h("input", { type: "text", spellcheck: false }), vMsg = h("textarea"), vSig = h("textarea", { spellcheck: false }), vOut = h("div");
  return [
    h("h2", {}, "Sign a message"),
    h("div", { className: "box" }, note("Proves that a text comes from the owner of an address. No coins move and nothing goes into the chain."),
      field("Your address", who), field("Message", msg),
      btns(job("Sign", out, async () => {
        if (!msg.value) throw new Error("Write a message first.");
        const s = C.hexToBytes(who.value), type = C.typeOfScript(s), text = msg.value;
        show(res); show(out, note("Signing…"));
        const { sig, pk } = await crypt("sign", type, derive(type, state.addrs[type].indexOf(who.value)), C.messageHash(text));
        const b64 = C.base64.encode(C.concatBytes(pk, sig));
        show(out);
        show(res, field("Signature. Send it together with the message and your address.", h("textarea", { value: b64, readOnly: true, className: "mono" })),
          btns(copyButton(() => b64), h("button", { className: "alt", onclick: () => download("signature.txt", b64) }, "Save as file")));
      })), out, res),
    h("h2", {}, "Check a signed message"),
    h("div", { className: "box" }, field("Address of the signer", vAddr), field("Message, exactly as it was signed", vMsg), field("Signature", vSig),
      btns(job("Check", vOut, async () => {
        const s = C.decodeAddress(vAddr.value.trim(), chain.hrp), parts = C.splitMessageSig(s, vSig.value);
        const good = !!parts && await crypt("verify", C.typeOfScript(s), parts.pk, parts.sig, C.messageHash(vMsg.value));
        show(vOut, good ? h("p", { className: "ok" }, "Valid. The owner of this address signed exactly this message.")
          : h("p", { className: "bad" }, "Not valid. The address, the message or the signature does not match."));
      })), vOut),
  ];
}

function stampTab() {
  const file = h("input", { type: "file" }), priv = h("input", { type: "checkbox" }), from = typeSelect(true), out = h("div"), res = h("div");
  const cFile = h("input", { type: "file" }), cSalt = h("input", { type: "file" }), cFp = h("input", { type: "text", spellcheck: false, placeholder: "optional" }), cOut = h("div");
  const reading = (o) => (p) => show(o, note(`Reading the file: ${p}%`));
  return [
    h("h2", {}, "Stamp a file"),
    h("div", { className: "box" }, note("Proves that a file existed at this time. Only its fingerprint goes into the chain. The file itself never leaves this computer."),
      field("File", file), check(priv, "Private: mix in a secret, so nobody can guess the file. You must keep a small extra file (.qdcsalt)."), field("Pay from", from),
      btns(job("Next", out, async () => {
        const f = file.files[0];
        if (!f) throw new Error("Choose a file first.");
        online(); show(res);
        const salt = priv.checked ? crypto.getRandomValues(new Uint8Array(32)) : null;
        const fp = await C.hashFile(f, salt, reading(out)), hex = C.bytesToHex(fp);
        const p = C.plan({ coins: unspent(), type: from.value, tip: wallet.tip, own: new Set(state.own), chain, data: fp });
        const st = h("div", { role: "status" }), left = chain.fork5555 - wallet.tip - 1;
        const later = C.dataFee(34, chain.fork5555, chain);
        const go = job("Stamp now", st, async () => {
          const id = await pay(p, (t) => show(st, note(t)));
          show(res, h("h3", { className: "ok" }, "Stamped"), note("It counts from the next block on. Check it below in some minutes."), h("p", { className: "mono" }, id),
            btns(copyButton(() => id), salt && h("button", { className: "alt", onclick: () => download(f.name + ".qdcsalt", C.saltFileText(f.name, salt, hex, id)) }, "Save the secret file again, with the transaction id")));
        });
        if (salt) go.disabled = true;
        show(out);
        show(res, h("h3", {}, "Check before you stamp"), h("table", {}, h("tr", {}, h("td", {}, "Fingerprint"), h("td", { className: "mono" }, hex)),
          h("tr", {}, h("td", {}, "Cost"), h("td", { className: "num" }, C.formatAmount(p.fee) + " QDC"))),
          left > 0 && chainName === "main" && h("p", { className: "bad" }, `Wait if you can: from block ${chain.fork5555} (${left} blocks from now) a stamp costs only about ${C.formatAmount(later)} QDC.`),
          salt && h("p", {}, "First save the secret file. Without it this stamp can never be proved."),
          btns(salt && h("button", { className: "alt", onclick: () => { download(f.name + ".qdcsalt", C.saltFileText(f.name, salt, hex)); go.disabled = false; } }, "Save the secret file"), go), st);
      })), out, res),
    h("h2", {}, "Check a file"),
    h("div", { className: "box" }, field("File", cFile), field("Secret file (.qdcsalt), only for a private stamp", cSalt), field("Or paste a fingerprint", cFp),
      btns(job("Check", cOut, async () => {
        let fp;
        if (cFile.files[0]) {
          let salt = null;
          if (cSalt.files[0] && !(salt = C.readSalt(await cSalt.files[0].text()))) throw new Error("There is no secret in that .qdcsalt file.");
          fp = C.bytesToHex(await C.hashFile(cFile.files[0], salt, reading(cOut)));
        } else fp = cFp.value.trim().toLowerCase();
        if (!/^[0-9a-f]{64}$/.test(fp)) throw new Error("Choose a file, or paste a fingerprint of 64 characters.");
        const { stamps } = await call("stamp/" + fp);
        const first = stamps.find((s) => s.height >= 0);
        show(cOut, first ? [h("p", { className: "ok" }, `Found. This exact file existed on ${new Date(first.time * 1000).toLocaleString()} (block ${first.height}).`), h("p", { className: "note mono" }, first.txid)]
          : stamps.length ? h("p", {}, "The stamp is waiting for its block. Check again in some minutes.")
          : h("p", { className: "bad" }, "Not found. The file was never stamped, it was changed, or it was a private stamp (then add the .qdcsalt file)."),
          h("p", { className: "note mono" }, "Fingerprint: " + fp));
      })), cOut),
  ];
}

function settingsGateway() {
  const g = h("input", { type: "text", value: gateway, spellcheck: false }), out = h("div");
  gatewayField = g;
  return h("div", { className: "box" }, h("h3", {}, "Gateway"),
    note("The gateway is a small program next to a Quidcoin node. It looks up your addresses and passes your signed payments on. It can see your addresses, but never your keys. The most private way is your own node."),
    shared && note("This page uses a shared gateway that someone runs for everybody. It works only while that computer is on."),
    field("Gateway address", g),
    btns(job("Save", out, async () => {
      let u;
      try { u = new URL(g.value.trim()); } catch { throw new Error("Write it like http://127.0.0.1:27390"); }
      if (!/^https?:$/.test(u.protocol)) throw new Error("Write it like http://127.0.0.1:27390");
      const i = await call("info", null, u.origin);
      if (i.name !== "quidcoin-gateway") throw new Error("This address is not a Quidcoin gateway.");
      gateway = g.value = u.origin; chosen = true; shared = false;
      try { localStorage.setItem(GATEWAY, gateway); } catch { /* not kept */ }
      wallet = null; shown = "";
      await refresh();
      show(out, h("p", { className: "ok" }, "Connected."));
    }, "alt")), out);
}

function settingsTab() {
  const out = h("div"), pw = h("input", { type: "password", autocomplete: "current-password" });
  return [settingsGateway(),
    h("div", { className: "box" }, h("h3", {}, "Show my 24 words"), field("Password", pw),
      btns(job("Show", out, async () => {
        const r = await C.unlock(JSON.parse(localStorage.getItem(STORE)), pw.value);
        pw.value = "";
        show(out, h("ol", { className: "words" }, r.state.words.split(" ").map((w, i) => h("li", {}, h("i", {}, String(i + 1)), w))));
      }, "alt")), out),
    note("The wallet locks itself after 15 minutes without use. The words also work in another browser: choose Restore there.")];
}

// ---- go ----

const host = location.hostname;
if (location.protocol === "http:" && !/^(localhost|127\.\d+\.\d+\.\d+|\[::1\])$/.test(host) && !host.endsWith(".onion")) {
  $("warn").textContent = "This page came over an unprotected connection. Someone in between could change it and steal your keys. Use https, a .onion address or your own computer.";
}
let storageOk = true;
try { localStorage.setItem(STORE + "-test", "1"); localStorage.removeItem(STORE + "-test"); } catch { storageOk = false; }
const framed = window.top !== window.self; // another site could lay its own buttons over this page
if (framed) show(app, h("p", { className: "bad" }, "For your safety this wallet does not work inside another page. Open it in its own tab."));
else if (storageOk) start();
else show(app, h("p", { className: "bad" }, "This browser does not allow the page to save anything, so a wallet would be lost. Allow storage for this page, or leave private mode."));
if (!framed) {
  refresh();
  setInterval(refresh, 15_000);
  addEventListener("focus", refresh); // coming back to the page
}
