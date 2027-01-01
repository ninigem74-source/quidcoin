#!/bin/sh
# Builds quid.wasm from the node's own signature code. Needs clang and lld (wasm-ld).
set -e
cd "$(dirname "$0")"
S=../../src
clang --target=wasm32 -O3 -flto -std=c11 -nostdlib -mbulk-memory -fvisibility=hidden -DNDEBUG \
  -Iinclude -I$S/slhdsa -I$S/mldsa \
  -DMLD_CONFIG_PARAMETER_SET=65 -DMLD_CONFIG_NAMESPACE_PREFIX=quid_mldsa \
  -DMLD_CONFIG_NO_RANDOMIZED_API -DMLD_CONFIG_INTERNAL_API_QUALIFIER=static \
  -Wl,--no-entry -Wl,-z,stack-size=1048576 -Wl,--stack-first -Wl,--strip-all \
  -o ${1:-quid.wasm} quid_wasm.c \
  $S/slhdsa/slh_dsa.c $S/slhdsa/slh_sha2.c $S/slhdsa/sha2_256.c $S/slhdsa/sha2_512.c $S/mldsa/mldsa_native.c
