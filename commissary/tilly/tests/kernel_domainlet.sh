#!/bin/sh
# Cephyr extraction, native adapter compilation and module loading, driven by
# one build-time pipeline script over a kernel manifest.
set -eu
tilly=$(realpath "$1")
cephyr=$(realpath "$2")
cd "$(dirname "$0")/.."
root=$(pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/empty" "$tmp/out"

cat > "$tmp/mixed.h" <<'C'
#include <stdint.h>
static inline double weighted(short left, double right) { return left - 1.25 * right; }
C
cat > "$tmp/manifest.json" <<JSON
{
  "schema": 1,
  "kernels": [
    {"name": "popcount", "header": "$root/../../millstone/kernels/mulib-popcount.h"},
    {"name": "adler32", "header": "$root/../../millstone/kernels/mulib-adler32.h",
     "functions": ["mulib_adler32"],
     "byte_spans": {"mulib_adler32": ["data", "length"]}},
    {"name": "mixed", "header": "$tmp/mixed.h"}
  ]
}
JSON

generate() {
    perl scripts/gen_domainlets.pl --source "$tmp/empty" --output "$tmp/out" \
        --kernel-manifest "$tmp/manifest.json" --cephyr "$cephyr" --quiet
}
generate
test -f "$tmp/out/popcount.lua"
test -f "$tmp/out/specs/popcount.domain"
grep -q '"mulib_popcount_u64"' "$tmp/out/specs/popcount.domain"
grep -q '"length": "length"' "$tmp/out/specs/adler32.domain"
python3 - "$tmp/out/index.json" <<'PY'
import json, sys
index = json.load(open(sys.argv[1]))
assert [d["name"] for d in index["domainlets"]] == ["popcount", "adler32", "mixed"], index
for entry in index["domainlets"]:
    assert entry["kind"] == "kernel"
    assert (sys.argv[1].rsplit("/", 1)[0] + "/" + entry["adapter"]).endswith(".so")
PY

cat > "$tmp/program.tly" <<'TLY'
G:Declare(Program, type: CLI, specs: YAML){
  $schema: "CLISpecs.schema.json@v1"
  name: "KernelTest"
};
G:Import(){domainlets.popcount};
G:Import(){domainlets.adler32};
G:Import(){domainlets.mixed};
popcount:mulib_popcount_u64(x: 255);
adler32:mulib_adler32(data: "hello");
mixed:weighted(right: 2, left: 8);
TLY
TILLY_DOMAINLET_PATH="$tmp/out" "$tilly" run "$tmp/program.tly" > "$tmp/results"
printf '8\n103547413\n5.5\n' > "$tmp/want"
cmp "$tmp/want" "$tmp/results"

# Range and type errors are reported by the adapter, not silently truncated.
sed -i 's/left: 8/left: 65536/' "$tmp/program.tly"
if TILLY_DOMAINLET_PATH="$tmp/out" "$tilly" run "$tmp/program.tly" > /dev/null 2> "$tmp/error"; then
    echo "expected an out-of-range argument to fail" >&2
    exit 1
fi
grep -q weighted "$tmp/error"
sed -i 's/left: 65536/left: 8/' "$tmp/program.tly"

# A signature the pipeline cannot marshal fails closed and keeps the previous
# spec, rather than guessing at the pointer's contract.
cp "$tmp/out/specs/adler32.domain" "$tmp/original"
python3 - "$tmp/manifest.json" <<'PY'
import json, sys
path = sys.argv[1]
data = json.load(open(path))
for kernel in data["kernels"]:
    if kernel["name"] == "adler32":
        kernel.pop("byte_spans")
json.dump(data, open(path, "w"), indent=2)
PY
if generate 2> "$tmp/error"; then
    echo "expected an unsupported signature to fail" >&2
    exit 1
fi
grep -q 'unsupported C type' "$tmp/error"
cmp "$tmp/original" "$tmp/out/specs/adler32.domain"

# Removing a kernel from the manifest removes its module and adapter.
python3 - "$tmp/manifest.json" <<'PY'
import json, sys
path = sys.argv[1]
data = json.load(open(path))
for kernel in data["kernels"]:
    if kernel["name"] == "adler32":
        kernel["byte_spans"] = {"mulib_adler32": ["data", "length"]}
data["kernels"] = [k for k in data["kernels"] if k["name"] != "mixed"]
json.dump(data, open(path, "w"), indent=2)
PY
generate
test ! -e "$tmp/out/mixed.lua"
test ! -e "$tmp/out/specs/mixed.domain"
if ls "$tmp/out"/mixed-*.so > /dev/null 2>&1; then
    echo "expected the stale adapter to be removed" >&2
    exit 1
fi
echo "kernel domainlet tests passed"
