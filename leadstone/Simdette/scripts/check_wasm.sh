#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
ZIG=${ZIG:-zig}
NODE=${NODE:-node}
BUILD=${BUILD:-build-wasm}
mkdir -p "$BUILD"
"$ZIG" c++ -std=c++20 -O1 -target wasm32-wasi -mcpu=generic+simd128 -DSIMDETTE_TEST_DEFAULT_ONLY -Iinclude tests/test_portable_simd.cpp -o "$BUILD/test.wasm"
"$NODE" - "$BUILD/test.wasm" <<'JS'
const fs = require('fs');
const { WASI } = require('wasi');
const wasi = new WASI({version:'preview1', args:[], env:{}, preopens:{}});
WebAssembly.instantiate(fs.readFileSync(process.argv[2]), {wasi_snapshot_preview1: wasi.wasiImport})
  .then(({instance}) => wasi.start(instance))
  .catch(error => { console.error(error); process.exit(1); });
JS
