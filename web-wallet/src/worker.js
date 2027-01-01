import { makeSigner } from "./signer.js";

let signer;
self.onmessage = ({ data: { id, op, args } }) => {
  try {
    if (op === "init") signer = makeSigner(args[0]);
    self.postMessage({ id, ok: op === "init" ? true : signer[op](...args) });
  } catch (err) {
    self.postMessage({ id, err: err.message });
  }
};
