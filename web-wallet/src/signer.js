// Copyright (c) 2026 The Quidcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

// The node's signature code (crypto/quid.wasm). Runs in a background worker so the page stays smooth.

export function makeSigner(wasmBytes) {
  const e = new WebAssembly.Instance(new WebAssembly.Module(wasmBytes), {}).exports;
  const put = (ptr, b) => new Uint8Array(e.memory.buffer).set(b, ptr);
  const get = (ptr, n) => new Uint8Array(e.memory.buffer).slice(ptr, ptr + n);
  const SIG = { vault: 29792, fast: 3309 }, PK = { vault: 64, fast: 1952 };
  const keygen = (type, secret) => {
    put(e.p_in(), secret);
    if ((type === "vault" ? e.vault_keygen() : e.fast_keygen()) !== 0) throw new Error("Making the key failed.");
    return get(e.p_pk(), PK[type]);
  };
  return {
    pubkey(type, secret) {
      try { return keygen(type, secret); } finally { e.wipe(); }
    },
    sign(type, secret, hash) {
      try {
        if (type === "vault") {
          keygen(type, secret);
          put(e.p_in(), get(e.p_sk(), 128));
        } else put(e.p_in(), secret);
        const rnd = get(e.p_rnd(), 32);
        crypto.getRandomValues(rnd);
        put(e.p_rnd(), rnd);
        put(e.p_hash(), hash);
        // The C code checks its own signature before handing it out.
        if ((type === "vault" ? e.vault_sign() : e.fast_sign()) !== 1) throw new Error("Signing failed.");
        return { sig: get(e.p_sig(), SIG[type]), pk: get(e.p_pk(), PK[type]) };
      } finally { e.wipe(); }
    },
    verify(type, pk, sig, hash) {
      if (pk.length !== PK[type] || sig.length !== SIG[type]) return false;
      put(e.p_pk(), pk); put(e.p_sig(), sig); put(e.p_hash(), hash);
      return (type === "vault" ? e.vault_verify() : e.fast_verify()) === 1;
    },
  };
}
