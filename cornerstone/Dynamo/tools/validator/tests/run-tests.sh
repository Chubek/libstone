#!/bin/sh
# Test suite for dynamo-validate (tools/validator).
#
# Covers: a valid document passes; an unknown key fails; a missing required
# field fails; malformed JSON is an operational error; schema-load failure is
# an error; a permissive schema is rejected by the strictness audit; type
# mismatches fail; project-mode pairing works (exact and dotted-prefix stem
# matching) and an unpaired contract is an error.
#
# usage: tools/validator/tests/run-tests.sh [path-to-dynamo-validate]
#
# If the binary path is omitted the suite builds it first via build.sh.

set -u

here=$(cd "$(dirname "$0")" && pwd)            # tools/validator/tests
validator_dir=$(cd "$here/.." && pwd)          # tools/validator
dynamo=$(cd "$validator_dir/../.." && pwd)     # cornerstone/Dynamo

bin=${1:-}
if [ -z "$bin" ]; then
    scratch=$(mktemp -d "${TMPDIR:-/tmp}/dynamo-validator-tests.XXXXXXXX") || exit 1
    trap 'rm -rf "$scratch"' EXIT HUP INT TERM
    bin=$scratch/dynamo-validate
    sh "$validator_dir/build.sh" "$bin" || exit 1
fi

cases="$here/cases"
project="$here/projects/demo"

pass=0
fail=0

# expect <name> <expected-rc> <command...>
expect() {
    name=$1
    want=$2
    shift 2
    out=$("$@" 2>&1)
    rc=$?
    if [ "$rc" -eq "$want" ]; then
        pass=$((pass + 1))
        echo "ok       $name (exit $rc)"
    else
        fail=$((fail + 1))
        echo "FAIL     $name: expected exit $want, got $rc"
        echo "$out" | sed 's/^/         | /'
        return 1
    fi
}

# expect_output <name> <substring> <command...>
expect_output() {
    name=$1
    needle=$2
    shift 2
    out=$("$@" 2>&1)
    case "$out" in
        *"$needle"*)
            pass=$((pass + 1))
            echo "ok       $name (output contains \"$needle\")"
            ;;
        *)
            fail=$((fail + 1))
            echo "FAIL     $name: output did not contain \"$needle\""
            echo "$out" | sed 's/^/         | /'
            ;;
    esac
}

V() { "$bin" "$@"; }

# 1. A valid document passes (exit 0).
expect "valid-document" 0 \
    V "$cases/valid.json" "$cases/facts.schema.json"

# 2. An unknown key fails (exit 1) and is named in the diagnostic.
expect "unknown-key" 1 \
    V "$cases/unknown-key.json" "$cases/facts.schema.json"
expect_output "unknown-key-named" "typo_field" \
    V "$cases/unknown-key.json" "$cases/facts.schema.json"

# 3. A missing required field fails (exit 1).
expect "missing-required" 1 \
    V "$cases/missing-required.json" "$cases/facts.schema.json"

# 4. Malformed JSON is an operational error (exit 2), not a validation miss.
expect "malformed-document" 2 \
    V "$cases/malformed.json" "$cases/facts.schema.json"

# 5. Schema-load failure is an error (exit 2): malformed schema JSON.
expect "malformed-schema" 2 \
    V "$cases/valid.json" "$cases/malformed-schema.json"

# 5b. Schema-load failure is an error (exit 2): missing schema file.
expect "missing-schema-file" 2 \
    V "$cases/valid.json" "$cases/does-not-exist.schema.json"

# 6. A permissive schema (no additionalProperties:false) is rejected by the
#    strictness audit (exit 2). With the audit disabled the same schema lets
#    an unknown key through (exit 0) — which is exactly why the audit is on
#    by default and why Dynamo schemas must set additionalProperties:false.
expect "permissive-schema-rejected" 2 \
    V "$cases/valid.json" "$cases/permissive-schema.json"
expect "permissive-schema-accepts-unknown-key-when-audit-off" 0 \
    V --no-strict-schema "$cases/unknown-key.json" \
      "$cases/permissive-schema.json"

# 7. Type mismatch fails (exit 1).
expect "type-mismatch" 1 \
    V "$cases/type-mismatch.json" "$cases/facts.schema.json"

# 8. Project mode: every JSON contract validates; non-JSON contracts are
#    listed as skipped; exit 0.
expect "project-mode" 0 \
    V --project "$project"
expect_output "project-mode-valid-line" "valid" \
    V --project "$project"
expect_output "project-skips-non-json" "skipped" \
    V --project "$project"

# 9. Project mode: a contract without a governing schema is an error (exit 2).
expect "project-unpaired-contract" 2 \
    V --project "$here/projects/unpaired"

expect "project-option-after-directory" 0 \
    V --project "$project" --no-strict-schema
expect "project-rejects-trailing-arguments" 2 \
    V --project "$project" unexpected
expect "project-rejects-leading-arguments" 2 \
    V unexpected --project "$project"
expect "project-rejects-unknown-option" 2 \
    V --project "$project" --unknown
expect "project-schema-is-not-contract" 2 \
    V --project "$here/projects/schemas-only"

echo
echo "passed: $pass  failed: $fail"
if [ "$fail" -ne 0 ]; then
    exit 1
fi
exit 0
