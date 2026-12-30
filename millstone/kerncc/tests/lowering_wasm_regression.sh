#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)
D=$(mktemp -d "${TMPDIR:-/tmp/opencode}/kernir-wasm.XXXXXX")
trap 'rm -rf "$D"' EXIT HUP INT TERM
KIR="$ROOT/cornerstone/Amalgam8/KernIR"
JSON="$ROOT/third_party/openaipp/third_party/nlohmann-json/single_include"
${CC:-cc} -std=c11 -I"$ROOT/millstone/kernels" -c "$KIR/src/hash.c" -o "$D/hash.o"
${CXX:-c++} -std=c++20 -O1 -DTEST_AMIR -I"$KIR/include" -I"$JSON" \
    -I"$ROOT/cornerstone/Amalgam8" -I"$ROOT/firestone/libdsl" -I"$ROOT/millstone/kernels" \
    "$ROOT/millstone/kerncc/tests/lowering_wasm_regression.cpp" \
    "$KIR/src/model.cpp" "$KIR/src/wasm.cpp" "$KIR/src/amir.cpp" \
    "$KIR/src/codec.cpp" "$D/hash.o" -o "$D/generate"
"$D/generate" "$D/test.wasm"
cat > "$D/oracle.c" <<'C'
#include <stdio.h>
int main(void) {
    int as[]={-100,-3,-1,0,1,3,100};
    unsigned bs[]={0,1,2,7,31};
    for(unsigned i=0;i<sizeof(as)/sizeof(*as);i++)
        for(unsigned j=0;j<sizeof(bs)/sizeof(*bs);j++) {
            int a=as[i];unsigned b=bs[j];
            if(!b)continue;
            printf("%d %d %d %u %d %u %u %u\n",
                   a&&(1u/b),a||(1u/b),a<b,b?(unsigned)a/b:0,
                   a>>b,(unsigned)-a+b,(unsigned)~a+b,(unsigned)!a+b);
        }
}
C
${CC:-cc} -std=c11 -O2 "$D/oracle.c" -o "$D/oracle"
"$D/oracle" > "$D/expected"
node - "$D/test.wasm" "$D/expected" <<'JS'
const fs=require('fs'), assert=require('assert');
const e=new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2]))).exports;
const expected=fs.readFileSync(process.argv[3],'utf8').trim().split('\n');
let i=0;
assert.strictEqual(e.land(0,0),0);
assert.strictEqual(e.lor(1,0),1);
assert.throws(()=>e.land(1,0),WebAssembly.RuntimeError);
assert.throws(()=>e.lor(0,0),WebAssembly.RuntimeError);
for(const a of [-100,-3,-1,0,1,3,100]) for(const b of [0,1,2,7,31]) {
    if(b===0) continue;
    const got=[e.land(a,b),e.lor(a,b),e.mixed_lt(a,b),
        b ? e.mixed_div(a,b)>>>0 : 0,e.shift(a,b),
        e.neg(a,b)>>>0,e.complement(a,b)>>>0,e.logical_not(a,b)>>>0];
    assert.deepStrictEqual(got,expected[i].split(' ').map(Number)); i++;
}
console.log(`Wasm/native: ${i} differential cases; short-circuit trap checks passed`);
JS
