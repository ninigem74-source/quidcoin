// The real wallet page in Chrome, against the gateway and a private regtest node.
// Run: node test/e2e.mjs <folder with quidcoind and quidcoin-cli> <gateway program> [run number]
import { spawn, execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { cpSync, mkdirSync, rmSync, writeFileSync, readFileSync } from "node:fs";
import { createServer } from "node:http";
import { setTimeout as sleep } from "node:timers/promises";
import { HDKey } from "@scure/bip32";
import { mnemonicToSeedSync } from "@scure/bip39";
import { chromium } from "playwright-core";

const [bin, gw, run = "1"] = process.argv.slice(2);
const dir = `/tmp/webwallet-e2e-${run}`, rpc = 29400 + 10 * run, web = rpc + 5, url = `http://127.0.0.1:${web}/`;
rmSync(dir, { recursive: true, force: true }); 
// E2E_CHAIN: a node folder with wallet "w" and 700 ready blocks, copied to save time.
if (process.env.E2E_CHAIN) cpSync(process.env.E2E_CHAIN, dir, { recursive: true });
mkdirSync(dir + "/files", { recursive: true });
let pass = 0, bad = 0;
const check = (name, ok, why = "") => { ok ? ++pass : ++bad; console.log(ok ? "PASS" : "FAIL", name, ok ? "" : JSON.stringify(why)); };
const cli = (...a) => {
  const w = a[0]?.w ? [`-rpcwallet=${a.shift().w}`] : [];
  const stdin = a.at(-1)?.stdin; if (stdin) a.pop();
  const o = execFileSync(`${bin}/quidcoin-cli`, ["-regtest", `-datadir=${dir}`, `-rpcport=${rpc}`, ...w, ...(stdin ? ["-stdin"] : []), ...a.map(String)], { encoding: "utf8", input: stdin, maxBuffer: 1 << 28, stdio: ["pipe", "pipe", "pipe"] }).trim();
  try { return JSON.parse(o); } catch { return o; }
};
const height = () => cli("getblockcount");
const until = async (f, ms = 40000) => { for (const t = Date.now(); Date.now() - t < ms; await sleep(250)) { try { const v = await f(); if (v) return v; } catch { /* not yet */ } } return false; };

const node = spawn(`${bin}/quidcoind`, ["-regtest", `-datadir=${dir}`, `-port=${rpc + 1}`, `-rpcport=${rpc}`, "-listen=0", "-printtoconsole=0", "-fallbackfee=0.0002", "-test=fork", "-test=fork4444", "-test=fork9999"], { stdio: "inherit" });
let gate, browser;
node.on("exit", (c) => { if (c) { console.log("FAIL the node stopped"); process.exit(1); } });
try {
  await until(() => cli("getblockcount") !== "", 90000);
  if (process.env.E2E_CHAIN) cli("loadwallet", "w"); else cli("createwallet", "w");
  const N = { w: "w" };
  if (!process.env.E2E_CHAIN) {
    // 60 coins on 60 addresses for the paying wallet (coins of one address are always joined), the rest to nobody
    for (let i = 0; i < 60; ++i) cli("generatetoaddress", 1, cli(N, "getnewaddress", "", "vault"));
    const nobody = cli("pqgetnewkey").address;
    while (height() < 700) cli("generatetoaddress", Math.min(50, 700 - height()), nobody);
  }
  const home = cli(N, "getnewaddress", "", "fast"); // Fast addresses start at block 200 here
  const mine = (n) => cli("generatetoaddress", n, home);
  if (process.argv[5] === "chain") throw new Error("chain ready");
  gate = spawn(gw, [`-listen=127.0.0.1:${web}`, `-datadir=${dir}`, `-rpcport=${rpc}`, "-nobrowser", "-testfork5555=800"], { stdio: ["ignore", "ignore", "inherit"] });

  browser = await chromium.launch({ executablePath: "/usr/bin/google-chrome", args: ["--no-sandbox"] });
  const errors = [];
  const openPage = async (target = url, size = { width: 1000, height: 900 }) => {
    const p = await (await browser.newContext({ acceptDownloads: true, viewport: size })).newPage();
    p.on("pageerror", (e) => errors.push(e.message));
    p.on("console", (m) => { if (m.type() === "error" && !/Failed to load resource/.test(m.text())) errors.push(m.text()); });
    await p.goto(target);
    return p;
  };
  const page = await openPage();
  const btn = (n, p = page) => p.getByRole("button", { name: n, exact: true });
  const tab = (n, p = page) => p.locator("nav button", { hasText: n }).click();
  const connected = (p = page) => until(async () => { await p.evaluate(() => dispatchEvent(new Event("focus"))); await sleep(200); return (await p.locator("#net").textContent()).includes(`block ${height()}`); });
  const settled = async (p = page) => { await connected(p); await sleep(300); };
  await until(async () => (await page.locator("#net").textContent()).includes("Connected"));

  // create
  await btn("Create a new wallet").click();
  const words = (await page.locator(".words li").allTextContents()).map((t) => t.replace(/^\d+/, ""));
  check("24 words", words.length === 24);
  await btn("I wrote them down").click();
  for (const l of await page.locator("label", { hasText: "Word number" }).all()) await l.locator("input").fill(words[+(await l.textContent()).match(/\d+/)[0] - 1]);
  await page.getByLabel("Choose a password").fill("test password");
  await page.getByLabel("Password again").fill("test password");
  await btn("Create wallet").click();
  await page.locator(".big").waitFor({ timeout: 30000 });
  check("saved wallet does not show the words", !(await page.evaluate(() => JSON.stringify(localStorage))).includes(words.slice(0, 3).join(" ")));

  const receive = async (type, p = page) => { await tab("Receive", p); await p.getByLabel("Kind of address").selectOption(type); return (await p.locator("p.mono").textContent()).trim(); };
  const fast = await receive("fast"), vault = await receive("vault");
  // the desktop wallet's own derivation must give the same addresses from the same words
  const x = HDKey.fromMasterSeed(mnemonicToSeedSync(words.join(" ")), { private: 0x04358394, public: 0x043587cf }).privateExtendedKey;
  const derive = (d) => { const i = cli("getdescriptorinfo", d); return cli("deriveaddresses", `${d}#${i.checksum}`, "[0,1]"); };
  check("same Fast address as the node's wallet code", derive(`mq(${x}/84h/0h/0h/0/*)`)[0] === fast);
  check("same Vault address as the node's wallet code", derive(`pq(${x}/86h/0h/0h/0/*)`)[0] === vault);

  const fund = async () => { for (let i = 0; i < 3; ++i) cli(N, "sendtoaddress", fast, 10); for (let i = 0; i < 2; ++i) cli(N, "sendtoaddress", vault, 10); mine(1); await settled(); };
  const scan = (a) => cli("scantxoutset", "start", JSON.stringify(a.map((s) => `addr(${s})`))).total_amount;
  const total = async (p = page) => { await tab("Wallet", p); return parseFloat(await p.locator(".big").textContent()); };
  const matches = (p = page) => until(async () => Math.abs((await total(p)) - scan([fast, vault])) < 1e-9, 25000);
  await fund();
  check("receives coins", await until(async () => (await total()) === 50), await total());

  const done = async (p = page) => {
    await p.locator("h3.ok, .bad[role=alert]").first().waitFor({ timeout: 60000 });
    if (await p.locator(".bad[role=alert]").count()) throw new Error("page says: " + (await p.locator(".bad[role=alert]").textContent()));
  };
  const send = async (type, to, amount, p = page) => {
    await settled(p); await tab("Send", p);
    await p.getByLabel("Pay from").selectOption(type);
    await p.getByLabel("To (address").fill(to);
    if (amount === "all") await p.getByLabel("Send everything").check(); else await p.getByLabel("Amount (QDC)").fill(String(amount));
    await btn("Next", p).click();
    await btn("Send now", p).click();
    await done(p);
    return (await p.locator("p.mono").textContent()).trim();
  };
  const witness = (id) => cli("getrawtransaction", id, 1).vin.map((i) => i.txinwitness.length);
  const got = (a) => cli(N, "getreceivedbyaddress", a, 1);

  // ---- before block 800 (stands for 5555) ----
  const a1 = cli(N, "getnewaddress", "", "fast"), a2 = cli(N, "getnewaddress", "", "vault");
  const t1 = await send("fast", a1, 25), t2 = await send("vault", `quidcoin:${a2}`, "all");
  check("before: every coin has its own signature", witness(t1).join() === "2,2,2" && witness(t2).join() === "2,2", [witness(t1), witness(t2)]);
  check("unconfirmed change is shown", (await until(async () => { const t = await total(); return t > 4.9 && t < 5; })), await total());
  mine(1);
  check("before: payments arrive", got(a1) === 25 && got(a2) > 19.99, [got(a1), got(a2)]);
  check("balance equals the node's", await matches());

  const stamp = async (name, text, priv) => { // priv: with a secret file
    writeFileSync(`${dir}/files/${name}`, text);
    await settled(); await tab("Stamp a file");
    await page.getByLabel("File", { exact: true }).first().setInputFiles(`${dir}/files/${name}`);
    if (priv) await page.getByLabel("Private: mix").check();
    await btn("Next").click();
    if (priv) {
      await btn("Save the secret file").waitFor();
      check("private stamp waits for the secret file", await btn("Stamp now").isDisabled());
      const dl = page.waitForEvent("download"); await btn("Save the secret file").click();
      await (await dl).saveAs(`${dir}/files/${name}.qdcsalt`);
    }
    const cost = parseFloat(await page.locator("tr", { hasText: "Cost" }).locator("td").last().textContent());
    await btn("Stamp now").click();
    await done();
    return { cost, id: (await page.locator("p.mono").first().textContent()).trim() };
  };
  const checkStamp = async (name, salt, p = page) => {
    await tab("Stamp a file", p);
    const box = p.locator(".box").last();
    await box.getByLabel("File", { exact: true }).setInputFiles(`${dir}/files/${name}`);
    if (salt) await box.getByLabel("Secret file").setInputFiles(`${dir}/files/${name}.qdcsalt`);
    await box.getByRole("button", { name: "Check" }).click();
    await box.getByText("Fingerprint:").waitFor();
    return box.textContent();
  };
  const s1 = await stamp("one.txt", "hello " + run, false);
  const third = cli("getblockstats", height(), '["subsidy"]').subsidy / 3e8;
  check("before: a stamp costs a third of the reward", Math.abs(s1.cost - third) < 0.01, [s1.cost, third]);
  mine(1); await settled();
  check("stamp is found by the page", (await checkStamp("one.txt")).includes("Found. This exact file"));
  const fs1 = cli("findstamp", `${dir}/files/one.txt`);
  check("stamp is found by the node", fs1.found === true && fs1.stamps[0].txid === s1.id, fs1);

  // ---- across the boundary: the next block is 800 ----
  await fund(); await fund();
  mine(799 - height()); await settled();
  check("at the boundary (tip 799)", height() === 799);
  const t3 = await send("fast", a1, 15);
  check("last block before the new rules: full signatures", witness(t3).join() === "2,2", witness(t3));
  mine(1);
  check("payment arrives in block 800", got(a1) === 40, got(a1));
  const t4 = await send("fast", a1, 30), t5 = await send("vault", a2, 25);
  check("from the new rules on: one signature per address", witness(t4)[0] === 2 && witness(t4).length > 2 && witness(t4).slice(1).every((n) => n === 1) && witness(t5).join() === "2,1,1", [witness(t4), witness(t5)]);
  mine(1);
  check("new rules: payments arrive", got(a1) === 70 && got(a2) > 44.99, [got(a1), got(a2)]);
  const s2 = await stamp("two.txt", "secret bid " + run, true);
  check("new rules: a stamp is about 100 times cheaper", s2.cost < third / 50, s2.cost);
  mine(1); await settled();
  check("private stamp is found with the secret", (await checkStamp("two.txt", true)).includes("Found. This exact file"));
  const fs2 = cli("findstamp", `${dir}/files/two.txt`, `${dir}/files/two.txt.qdcsalt`);
  check("node accepts the page's secret file", fs2.found === true, fs2);
  check("private stamp is not found without it", cli("findstamp", `${dir}/files/two.txt`).found === false);
  check("balance equals the node's", await matches());

  // ---- across the block-9999 update (block 900 here): payments keep the same rules ----
  mine(899 - height()); await settled();
  await send("fast", a1, 2);
  const s3 = await stamp("three.txt", "third " + run, false);
  mine(1); await settled();
  check("payment and stamp arrive in block 900", height() === 900 && got(a1) === 72 && cli("findstamp", `${dir}/files/three.txt`).stamps?.[0]?.txid === s3.id, got(a1));
  await send("vault", a2, 2);
  mine(1);
  check("after block 900 a Vault payment arrives", got(a2) > 46.99, got(a2));
  check("after block 900 the balance equals the node's", await matches());

  // ---- a second payment while the gateway still lists the first one's coins as unspent ----
  await fund(); await matches();
  let stale;
  await page.route("**/api/coins", async (route) => { stale ??= await (await route.fetch()).text(); await route.fulfill({ contentType: "application/json", body: stale }); });
  await settled();
  const q1 = await send("fast", a1, 1), q2 = await send("fast", a1, 1), q3 = (await stamp("four.txt", "fourth " + run, false)).id;
  await page.unroute("**/api/coins");
  const waiting = cli("getrawmempool");
  check("payments right after each other use different coins", [q1, q2, q3].every((t) => waiting.includes(t)), [q1, q2, q3, waiting]);
  mine(1); await settled();
  check("afterwards the balance equals the node's", await matches());

  // ---- messages ----
  const msg = "I own this address – ₹ " + run;
  for (const [type, a] of [["Fast", fast], ["Vault", vault]]) {
    await tab("Sign a message");
    await page.getByLabel("Your address").selectOption({ label: a });
    await page.getByLabel("Message", { exact: true }).fill(msg);
    await btn("Sign").click();
    const sig = await page.getByLabel("Signature. Send").inputValue({ timeout: 60000 });
    check(`node accepts the ${type} message signature`, cli("verifymessage", { stdin: `${a}\n${sig}\n${msg}\n` }) === true);
    check(`node refuses it for other text (${type})`, cli("verifymessage", { stdin: `${a}\n${sig}\n${msg}.\n` }) === false);
  }
  const nodeSig = cli(N, "signmessage", a2, "from the node");
  const verify = async (m) => {
    await page.getByLabel("Address of the signer").fill(a2); await page.getByLabel("Message, exactly").fill(m); await page.getByLabel("Signature", { exact: true }).fill(nodeSig);
    await btn("Check").click();
    return until(async () => { const t = await page.locator(".box").last().textContent(); return /Not valid\./.test(t) ? "bad" : /Valid\./.test(t) ? "good" : false; });
  };
  check("page accepts the node's signature", (await verify("from the node")) === "good");
  check("page refuses a changed message", (await verify("From the node")) === "bad");

  // ---- mistakes ----
  await tab("Send");
  const attempt = async (to, amount) => { await page.getByLabel("To (address").fill(to); await page.getByLabel("Amount (QDC)").fill(amount); await btn("Next").click(); return page.locator(".bad[role=alert]").textContent(); };
  check("wrong address is refused", /not a valid/.test(await attempt(a1.slice(0, -1) + (a1.endsWith("q") ? "p" : "q"), "1")));
  check("too much is refused", /Not enough/.test(await attempt(a1, "100000")));
  check("bad amount is refused", /Write the amount/.test(await attempt(a1, "1,5")));

  // ---- restore in another browser, with a second address ----
  await tab("Receive"); await page.getByLabel("Kind of address").selectOption("fast");
  await btn("New address").click();
  const fast2 = await until(async () => { const t = (await page.locator("p.mono").textContent()).trim(); return t !== fast && t; });
  const last = cli(N, "sendtoaddress", fast2, 3); mine(1); await settled();
  const want = await until(async () => { const t = await total(); return Math.abs(t - scan([fast, vault, fast2])) < 1e-9 && t; });
  const page2 = await openPage(url, { width: 390, height: 800 });
  await btn("Restore with 24 words", page2).click();
  await page2.getByLabel("Your 24 words").fill(words.join(" "));
  await page2.getByLabel("Choose a password").fill("another password"); await page2.getByLabel("Password again").fill("another password");
  await btn("Restore", page2).click();
  await page2.locator(".big").waitFor({ timeout: 90000 });
  check("restore finds all coins and addresses", want && (await until(async () => (await total(page2)) === want)), want);
  if (run === "1") {
    await page2.screenshot({ path: dir + "/phone.png", fullPage: true });
    for (const t of ["Wallet", "Receive", "Send", "Sign a message", "Stamp a file", "Settings"]) { await tab(t); await sleep(200); await page.screenshot({ path: `${dir}/${t.split(" ")[0]}.png`, fullPage: true }); }
  }

  // ---- lock ----
  await btn("Lock").click();
  await page.getByLabel("Password").fill("wrong"); await btn("Open wallet").click();
  check("wrong password is refused", /Wrong password/.test(await page.locator(".bad[role=alert]").textContent({ timeout: 20000 })));
  await page.getByLabel("Password").fill("test password"); await btn("Open wallet").click();
  check("opens with the right password", (await until(async () => (await total()) === want)));

  // ---- chain changes its mind: the gateway must follow ----
  const old = cli("getblockhash", height() - 1);
  cli("invalidateblock", old); await connected();
  // the undone payments wait again; the node drops the last one if it was locked to a later block
  const back = cli("getrawmempool").includes(last) ? 3 : 0;
  check("follows undone blocks", await until(async () => Math.abs((await total()) - (want - 3 + back)) < 1e-9), { want, back });
  cli("generatetoaddress", 4, cli(N, "getnewaddress", "", "fast")); await connected();
  check("follows the new chain", await until(async () => Math.abs((await total()) - scan([fast, vault, fast2])) < 1e-9 && !(await page.locator("td", { hasText: "Waiting for a block" }).count())));

  // ---- opened as a file, gateway set by hand ----
  const page3 = await openPage("file://" + new URL("../gateway/wallet.html", import.meta.url).pathname);
  await page3.getByLabel("Gateway address").fill(url); await btn("Save", page3).click();
  check("works as a saved file with a gateway address", await until(async () => (await page3.locator("#net").textContent()).includes("Connected")));
  await btn("Restore with 24 words", page3).click();
  await page3.getByLabel("Your 24 words").fill(words.join(" "));
  await page3.getByLabel("Choose a password").fill("another password"); await page3.getByLabel("Password again").fill("another password");
  await btn("Restore", page3).click();
  check("signing code runs from a saved file", !!(await page3.locator(".big").waitFor({ timeout: 90000 }).then(() => true)));

  // ---- opened from a plain site (the explorer link): the gateway comes from gateway.json ----
  const site = createServer((q, r) => {
    const f = { "/w/": ["text/html", readFileSync(new URL("../gateway/wallet.html", import.meta.url))], "/w/gateway.json": ["application/json", JSON.stringify({ gateways: ["http://127.0.0.1:9", url.slice(0, -1)] })],
      "/off/": ["text/html", readFileSync(new URL("../gateway/wallet.html", import.meta.url))], "/off/gateway.json": ["application/json", '{"gateways":["http://127.0.0.1:9"]}'], "/frame": ["text/html", '<iframe src="/w/"></iframe>'] }[q.url];
    r.writeHead(f ? 200 : 404, { "Content-Type": f?.[0] ?? "text/plain" }); r.end(f?.[1]);
  });
  await new Promise((ok) => site.listen(web + 1, "127.0.0.1", ok));
  const other = `http://127.0.0.1:${web + 1}`;
  const net = (p, t) => until(async () => (await p.locator("#net").textContent()).includes(t));
  const page4 = await openPage(other + "/w/");
  check("the explorer link connects by itself, past a gateway that is off", await net(page4, "Connected"));
  check("it shows the gateway it uses", (await page4.getByLabel("Gateway address").inputValue()) === url.slice(0, -1));
  await btn("Restore with 24 words", page4).click();
  await page4.getByLabel("Your 24 words").fill(words.join(" "));
  await page4.getByLabel("Choose a password").fill("another password"); await page4.getByLabel("Password again").fill("another password");
  await btn("Restore", page4).click(); await page4.locator(".big").waitFor({ timeout: 90000 });
  await connected(page4); const was = await total(page4);
  const fromLink = await send("fast", a1, 1, page4); mine(1);
  check("a payment from the explorer link arrives", cli("getrawtransaction", fromLink, 1, cli("getbestblockhash")).confirmations === 1 && await until(async () => { const t = await total(page4); return t < was - 1 && t > was - 1.01; }));
  check("a shared gateway that is off is explained", await net(await openPage(other + "/off/"), "shared gateway is offline"));
  const fr = (await openPage(other + "/frame")).frameLocator("iframe");
  check("the wallet refuses to run inside another page", /own tab/.test(await fr.locator("#app").textContent()));
  site.close();

  // ---- the gateway refuses nonsense ----
  const api = async (p, b) => { const r = await fetch(url + "api/" + p, b && { method: "POST", body: b }); return [r.status, await r.json()]; };
  check("bad requests get an error, not a crash", (await Promise.all([api("coins", "{"), api("coins", '{"addresses":["x"]}'), api("send", '{"hex":"00"}'), api("prevtx", `{"txids":["${"0".repeat(64)}"]}`), api("stamp/zz"), api("send")])).every(([s, j]) => s >= 400 && j.error));
  const html = readFileSync(new URL("../gateway/wallet.html", import.meta.url));
  check("gateway serves exactly the built page", createHash("sha256").update(html).digest("hex") === createHash("sha256").update(Buffer.from(await (await fetch(url)).arrayBuffer())).digest("hex"));
  check("no page errors", errors.length === 0, errors);
} catch (e) {
  await browser?.contexts()[0]?.pages()[0]?.screenshot({ path: dir + "/failed.png" });
  check("run finished", false, String(e.stack).slice(0, 900));
} finally {
  await browser?.close(); gate?.kill(); node.kill("SIGTERM");
  console.log(`run ${run}: ${pass} passed, ${bad} failed`);
  process.exitCode = bad ? 1 : 0;
}
