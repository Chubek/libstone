#!/bin/sh
# A full Linux integration run must not disguise missing engines as passing tests.
set -eu
cd "$(dirname "$0")/.."
PERL=${PERL:-perl}
if [ -z "${NEOTMG_LUA:-}" ]; then
    for name in lua lua5.4 texlua; do
        if command -v "$name" >/dev/null 2>&1; then NEOTMG_LUA=$name; break; fi
    done
fi
if [ -z "${NEOTMG_XTL:-}" ]; then
    if command -v xtlsh >/dev/null 2>&1; then NEOTMG_XTL=xtlsh; else NEOTMG_XTL=tclsh; fi
fi
PROTOC=${PROTOC:-protoc}
export NEOTMG_LUA NEOTMG_XTL PROTOC
for dep in "$PERL" "${NEOTMG_LUA:?Lua required}" "$NEOTMG_XTL" "$PROTOC" \
    "${NEOTMG_CODEGEN:-build/neo-codegen}" "${NEOTMG_MULL:-build/neo-mull}" \
    "${NEOTMG_CCAMR:-bin/neo-ccamr}" "${NEOTMG_MLVM:-build/neo-mlvm}" "${NEOTMG_DIAGNOSTICS:-build/neo-diagnostics}" build/neo-codegen-firestone; do
    command -v "$dep" >/dev/null 2>&1 || { printf 'check: missing %s\n' "$dep" >&2; exit 1; }
done
"$PERL" -Ilib -MNeoTMG::Native -e 1
printf 'Lua runtime: %s; Tcl-compatible runtime: %s; protoc: %s\n' "$NEOTMG_LUA" "$NEOTMG_XTL" "$PROTOC"
log=$(mktemp)
trap 'rm -f "$log"' 0 HUP INT TERM
if "$PERL" -S prove -lv t >"$log" 2>&1; then
    cat "$log"
else
    cat "$log"
    exit 1
fi
if grep -Ei 'skipped:|#[[:space:]]*skip([[:space:]]|$)' "$log" >/dev/null; then
    printf 'check: a required test was skipped\n' >&2
    exit 1
fi

# Exercise the independent Firestone SSA verifier / parallel copy profile too.
if NEOTMG_CODEGEN="$PWD/build/neo-codegen-firestone" NEOTMG_REQUIRE_FIRESTONE=1 \
    "$PERL" -S prove -lv t/native_backend.t t/extensions.t t/mlvm_backend.t >"$log" 2>&1; then
    cat "$log"
else
    cat "$log"
    exit 1
fi
if grep -Ei 'skipped:|#[[:space:]]*skip([[:space:]]|$)' "$log" >/dev/null; then
    printf 'check: a required Firestone-profile test was skipped\n' >&2
    exit 1
fi
