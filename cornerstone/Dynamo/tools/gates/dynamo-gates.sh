#!/bin/sh
# dynamo-gates.sh — Dynamo validation gates (cornerstone/Dynamo/AGENTS.md §8).
#
# Runs the checks an agent's change is measured against until a driver exists:
#
#   1. python3 -m json.tool over every JSON contract and schema under
#      cornerstone/Dynamo (the two intentionally malformed fixtures of the
#      validator test suite are excluded — they exist to produce errors);
#   2. parse the local binding registry and validate the root MANIFEST.yaml;
#   3. YAML and CSV contracts validated against their *.schema.json from
#      their canonical JSON views (docs/04 §4.1, §4.7), via python jsonschema;
#   4. every Pebble path named in interop/PEBBLE_BINDINGS.yaml exists in the
#      checkout;
#   5. a relative-link check over the markdown files introduced with the
#      validator and gates, plus docs/04-contracts.md;
#   6. validate each example's project contracts or standalone pipeline
#      document; the validator is built first if it is not present;
#   7. mahak validate on the opt-in Mahak profile, when a mahak binary is on
#      PATH (skipped with a notice otherwise; never a benchmark run).
#
# usage: tools/gates/dynamo-gates.sh
# exit: 0 all gates pass, 1 at least one gate failed.

set -u

dynamo=$(cd "$(dirname "$0")/../.." && pwd)   # cornerstone/Dynamo
repo=$(cd "$dynamo/../.." && pwd)             # libstone root

fail=0
count_ok=0

report() {
    # report <status> <detail...>
    if [ "$1" = ok ]; then
        count_ok=$((count_ok + 1))
        printf 'ok       %s\n' "$2"
    else
        fail=1
        printf 'FAIL     %s\n' "$2"
        shift 2
        [ "$#" -gt 0 ] && printf '%s\n' "$@" | sed 's/^/         | /'
    fi
}

echo "== gate 1: JSON parse (python3 -m json.tool) over contracts and schemas"
json_files=$(find "$dynamo" -type f -name '*.json' \
    ! -path '*/tools/validator/tests/cases/malformed.json' \
    ! -path '*/tools/validator/tests/cases/malformed-schema.json' | sort)
n_json=0
n_json_bad=0
for f in $json_files; do
    n_json=$((n_json + 1))
    if ! python3 -m json.tool "$f" >/dev/null 2>&1; then
        n_json_bad=$((n_json_bad + 1))
        echo "  malformed: $f"
    fi
done
if [ "$n_json_bad" -eq 0 ]; then
    report ok "gate 1: $n_json JSON files parse"
else
    report fail "gate 1: $n_json_bad of $n_json JSON files failed to parse"
fi

echo "== gate 2: local binding registry and repository manifest"
if python3 -c 'import sys, yaml; yaml.safe_load(open(sys.argv[1]))' \
    "$dynamo/interop/PEBBLE_BINDINGS.yaml"; then
    report ok "gate 2: PEBBLE_BINDINGS.yaml parses"
else
    report fail "gate 2: PEBBLE_BINDINGS.yaml does not parse"
fi
if python3 "$repo/scripts/manifest.py" validate; then
    report ok "gate 2: MANIFEST.yaml validates"
else
    report fail "gate 2: MANIFEST.yaml does not validate"
fi

echo "== gate 3: YAML/CSV contracts validated from canonical JSON views"
python3 - "$dynamo" <<'PY'
import csv
import json
import pathlib
import sys

import jsonschema
import yaml

dynamo = pathlib.Path(sys.argv[1])
problems = []
checked = 0

def coerce(cell):
    try:
        return int(cell)
    except ValueError:
        pass
    try:
        return float(cell)
    except ValueError:
        return cell

def check_document(doc, schema, label):
    global checked
    checked += 1
    errors = list(jsonschema.Draft7Validator(schema).iter_errors(doc))
    for e in errors:
        where = "/".join(str(p) for p in e.absolute_path) or "<root>"
        problems.append(f"{label}: {where}: {e.message}")
    if not errors:
        print(f"valid    {label}")

for contracts in sorted(dynamo.glob("examples/*/contracts")):
    # YAML contracts: canonical JSON view = yaml.safe_load, with the
    # "schema" header (which names the governing schema) removed first.
    for doc_path in sorted(contracts.glob("*.yaml")):
        schema_path = doc_path.with_suffix("").with_suffix(".schema.json")
        if not schema_path.exists():
            problems.append(f"{doc_path}: no governing {schema_path.name}")
            continue
        schema = json.loads(schema_path.read_text())
        doc = yaml.safe_load(doc_path.read_text())
        declared = doc.pop("schema", None)
        if declared is not None and schema.get("$id") and declared != schema["$id"]:
            problems.append(
                f"{doc_path}: schema header '{declared}' does not match "
                f"schema $id '{schema['$id']}'")
        check_document(doc, schema, str(doc_path.relative_to(dynamo)))

    # CSV contracts: canonical JSON view = {<array-key>: [typed rows]}, where
    # <array-key> is the top-level array property of the governing schema.
    for doc_path in sorted(contracts.glob("*.csv")):
        schema_path = doc_path.with_suffix(".schema.json")
        if not schema_path.exists():
            problems.append(f"{doc_path}: no governing {schema_path.name}")
            continue
        schema = json.loads(schema_path.read_text())
        array_keys = [k for k, v in schema.get("properties", {}).items()
                      if isinstance(v, dict) and v.get("type") == "array"]
        if len(array_keys) != 1:
            problems.append(
                f"{doc_path}: governing schema must declare exactly one "
                f"top-level array property (found {array_keys})")
            continue
        rows = [
            {k: coerce(v) for k, v in row.items()}
            for row in csv.DictReader(doc_path.open())
        ]
        check_document({array_keys[0]: rows}, schema,
                       str(doc_path.relative_to(dynamo)))

if problems:
    print("gate 3 FAILED:")
    for p in problems:
        print(f"  {p}")
    sys.exit(1)
print(f"gate 3: {checked} non-JSON contract(s) validated from canonical JSON views")
PY
if [ $? -eq 0 ]; then
    report ok "gate 3: YAML/CSV contracts validate against their schemas"
else
    report fail "gate 3: a YAML/CSV contract failed schema validation"
fi

echo "== gate 4: every Pebble path in PEBBLE_BINDINGS.yaml exists in the checkout"
python3 - "$repo" <<'PY'
import pathlib
import sys
import yaml

repo = pathlib.Path(sys.argv[1])
registry = yaml.safe_load((repo / "cornerstone/Dynamo/interop/PEBBLE_BINDINGS.yaml").read_text())
missing = []
for binding in registry.get("bindings", []):
    pebble = binding.get("pebble", "")
    if not pebble or (repo / pebble).exists():
        continue
    missing.append(pebble)
if missing:
    print("gate 4 FAILED; missing paths:")
    for m in missing:
        print(f"  {m}")
    sys.exit(1)
n = len(registry.get("bindings", []))
print(f"gate 4: {n} binding(s), all Pebble paths exist")
PY
if [ $? -eq 0 ]; then
    report ok "gate 4: Pebble paths exist"
else
    report fail "gate 4: a Pebble path named in PEBBLE_BINDINGS.yaml is missing"
fi

echo "== gate 5: relative-link check over the markdown touched by this change"
python3 - "$dynamo" "$repo" <<'PY'
import pathlib
import re
import sys

dynamo = pathlib.Path(sys.argv[1])
repo = pathlib.Path(sys.argv[2])

# The markdown files introduced or edited with the validator/gates change.
targets = sorted(dynamo.glob("tools/**/*.md")) + [
    dynamo / "docs/04-contracts.md",
]
targets = [t for t in targets if t.exists()]

link_re = re.compile(r"\[[^\]]*\]\(([^)\s]+)\)")
missing = []
n_links = 0
for md in targets:
    for m in link_re.finditer(md.read_text()):
        target = m.group(1)
        if target.startswith(("http://", "https://", "mailto:", "#")):
            continue
        n_links += 1
        path_part = target.split("#", 1)[0]
        if not path_part:
            continue  # pure anchor link
        resolved = (md.parent / path_part).resolve()
        if not resolved.exists():
            missing.append(f"{md.relative_to(repo)} -> {target}")

if missing:
    print("gate 5 FAILED; broken relative links:")
    for m in missing:
        print(f"  {m}")
    sys.exit(1)
print(f"gate 5: {n_links} relative link(s) over {len(targets)} markdown file(s) resolve")
PY
if [ $? -eq 0 ]; then
    report ok "gate 5: markdown relative links resolve"
else
    report fail "gate 5: a relative markdown link is broken"
fi

echo "== gate 6: validate example contracts and the standalone strict pipeline"
bin=/mnt/warble/tempdir/opencode/dynamo-build/dynamo-validate
if [ ! -x "$bin" ]; then
    sh "$dynamo/tools/validator/build.sh" "$bin" >/dev/null || {
        report fail "gate 6: could not build dynamo-validate"
        bin=""
    }
fi
if [ -n "$bin" ] && [ -x "$bin" ]; then
    for d in "$dynamo"/examples/*/; do
        example=$(basename "$d")
        case "$example" in
            13-strict-pipeline)
                set -- "${d}pipeline.json" "${d}pipeline.schema.json"
                ;;
            *)
                set -- --project "$d"
                ;;
        esac
        if out=$("$bin" "$@" 2>&1); then
            report ok "gate 6: $example validates"
        else
            report fail "gate 6: $example failed (rc=$?)" "$out"
        fi
    done
fi

echo "== gate 7: mahak validate on the opt-in Mahak profile (skipped unless mahak is on PATH)"
if command -v mahak >/dev/null 2>&1; then
    (cd "$repo" && mahak validate moonstone/mahak/suites/dynamo-ir.json >/dev/null 2>&1)
    if [ $? -eq 0 ]; then
        report ok "gate 7: mahak validate moonstone/mahak/suites/dynamo-ir.json"
    else
        report fail "gate 7: mahak validate failed"
    fi
else
    printf 'skip     gate 7: no mahak binary on PATH; profile check not run (measurement remains opt-in)\n'
fi

echo
echo "gates passed: $count_ok  failed: $([ "$fail" -ne 0 ] && echo yes || echo no)"
if [ "$fail" -ne 0 ]; then
    exit 1
fi
exit 0
