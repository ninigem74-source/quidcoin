// Puts the whole wallet into one file: gateway/wallet.html. Run: sh crypto/build.sh && npm ci && node build.mjs
import { build } from "esbuild";
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

process.chdir(import.meta.dirname);
const common = { bundle: true, write: false, minify: true, format: "iife", target: "es2022", legalComments: "none", charset: "ascii" };
const worker = (await build({ ...common, entryPoints: ["src/worker.js"] })).outputFiles[0].text;
const ui = (await build({
  ...common, entryPoints: ["src/ui.js"], loader: { ".wasm": "binary" },
  plugins: [{ name: "worker", setup(b) {
    b.onResolve({ filter: /^worker-code$/ }, () => ({ path: "worker-code", namespace: "w" }));
    b.onLoad({ filter: /.*/, namespace: "w" }, () => ({ contents: worker, loader: "text" }));
  } }],
})).outputFiles[0].text.trim().replaceAll("</script", "<\\/script");
const hash = "sha256-" + createHash("sha256").update(ui).digest("base64");
const symbol = "data:image/svg+xml;base64," + readFileSync("../release-files/quidcoin-symbol.svg").toString("base64");
const html = readFileSync("src/index.html", "utf8").replaceAll("%SYMBOL%", symbol).replace("%SCRIPT_HASH%", () => hash).replace("%SCRIPT%", () => ui);
writeFileSync("gateway/wallet.html", html);
console.log("gateway/wallet.html", html.length, "bytes, sha256", createHash("sha256").update(html).digest("hex"));
