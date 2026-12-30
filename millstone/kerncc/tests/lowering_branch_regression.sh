#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../../.." && pwd)
KCC=${1:-"$ROOT/millstone/kerncc/build/kerncc"}
KIR=${2:-"$ROOT/millstone/kerncc/build/kernir"}
D=$(mktemp -d "${TMPDIR:-/tmp/opencode}/kernir-branch.XXXXXX")
trap 'rm -rf "$D"' EXIT HUP INT TERM
FIXTURE="$ROOT/millstone/kerncc/tests/lowering_branch_fixture.h"
"$KCC" "$FIXTURE" -o "$D/branch.json"
"$KIR" verify "$D/branch.json"
"$KIR" emit "$D/branch.json" --target wasm32 -o "$D/branch.wasm"
"$KIR" emit "$D/branch.json" --target amir -o "$D/branch.amir.json"
printf '%s\n' 'int incomplete(int a) { if (a) return 1; }' > "$D/incomplete.h"
"$KCC" "$D/incomplete.h" -o "$D/incomplete.json"
if "$KIR" emit "$D/incomplete.json" --target wasm32 -o "$D/incomplete.wasm" 2>"$D/error"; then
    echo "missing-return function was accepted" >&2; exit 1
fi
grep -q 'Wasm i32 subset rejects' "$D/error"
printf '%s\n' 'int loop(int a) { while (a) return a; return 0; }' > "$D/loop.h"
"$KCC" "$D/loop.h" -o "$D/loop.json"
if "$KIR" emit "$D/loop.json" --target wasm32 -o "$D/loop.wasm" 2>"$D/error"; then
    echo "unsupported loop was accepted" >&2; exit 1
fi
grep -q 'Wasm i32 subset rejects' "$D/error"
printf '%s\n' 'int dead(int a) { return a; while (a) return a; }' > "$D/dead.h"
"$KCC" "$D/dead.h" -o "$D/dead.json"
if "$KIR" emit "$D/dead.json" --target wasm32 -o "$D/dead.wasm" 2>"$D/error"; then
    echo "unsupported unreachable loop was accepted" >&2; exit 1
fi
grep -q 'Wasm i32 subset rejects' "$D/error"
cat > "$D/oracle.c" <<'C'
#include <stdio.h>
#include "lowering_branch_fixture.h"
int main(void) {
    for (int a=-20; a<=20; a++)
        for (int b=-20; b<=20; b++)
            printf("%d %d %d\n", choose(a,b), nested(a,b), guarded(a,b));
}
C
${CC:-cc} -std=c11 -O2 -I"$(dirname "$FIXTURE")" "$D/oracle.c" -o "$D/oracle"
"$D/oracle" > "$D/expected"
node - "$D/branch.wasm" "$D/expected" <<'JS'
const fs = require('fs'), assert = require('assert');
const e = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2]))).exports;
const expected = fs.readFileSync(process.argv[3], 'utf8').trim().split('\n');
let i=0;
for (let a=-20; a<=20; a++) for (let b=-20; b<=20; b++) {
    assert.deepStrictEqual([e.choose(a,b),e.nested(a,b),e.guarded(a,b)],
        expected[i++].split(' ').map(Number));
}
console.log(`Wasm/native branches: ${i} input pairs, ${3*i} results`);
JS
