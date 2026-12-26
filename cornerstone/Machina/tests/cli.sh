#!/bin/sh
set -eu
M=${MACHINA_TEST_BINARY:-./build/machina}
p=examples/calc/project.mvm
src=examples/calc/demo.calc
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
expect_status() {
    want=$1
    shift
    status=0
    "$@" > "$tmp/stdout" 2> "$tmp/stderr" || status=$?
    if [ "$status" -ne "$want" ]; then
        printf 'Expected exit status %s, got %s: %s\n' "$want" "$status" "$*" >&2
        cat "$tmp/stdout" "$tmp/stderr" >&2
        return 1
    fi
}
test "$("$M" --version)" = "Machina $(cat VERSION)"
"$M" --help | grep 'machina run PROJECT'
"$M" check "$p" | grep 'checked Calc'
"$M" derive "$p" | grep 'MUL() stack 2 -> 1'
"$M" ast "$p" "$src" | grep 'Integer'
"$M" build "$p" "$src" -o "$tmp/calc.mbc"
"$M" verify "$p" "$tmp/calc.mbc" --bytecode | grep verified
"$M" disasm "$p" "$tmp/calc.mbc" --bytecode > "$tmp/calc.asm"
"$M" assemble "$p" "$tmp/calc.asm" -o "$tmp/out.mbc"
cmp "$tmp/out.mbc" "$tmp/calc.mbc"
"$M" export "$p" "$src" -o "$tmp/module.cpp"
"${MACHINA_TEST_CXX:-c++}" -std=c++17 -Iinclude -shared -fPIC "$tmp/module.cpp" -o "$tmp/module.so"
"$M" run "$p" "$tmp/out.mbc" --bytecode --tier ref | grep 'status=halted result=9'
"$M" run "$p" "$src" --tier baseline | grep 'status=halted result=9'
"$M" run "$p" "$src" --tier opt | grep 'status=halted result=9'
"$M" differential "$p" "$src" | grep 'tiers agree'
"$M" profile "$p" "$src" | grep 'MUL 1'
"$M" differential examples/register/project.mvm examples/register/demo.reg | grep 'result=48'

expect_status 2 "$M" typo "$tmp/missing.mvm" "$src"
grep 'unknown command typo' "$tmp/stderr"
expect_status 2 "$M" build "$p" "$src" --bytecode -o "$tmp/invalid.mbc"
grep 'unknown option --bytecode for build' "$tmp/stderr"
test ! -e "$tmp/invalid.mbc"
expect_status 2 "$M" verify "$p" "$src" --fuel 1
grep 'unknown option --fuel for verify' "$tmp/stderr"
expect_status 2 "$M" run "$p" "$src" --trace --tier opt
grep -- '--trace requires --tier ref' "$tmp/stderr"
expect_status 0 "$M" run "$p" "$src" --trace --tier ref
grep 'pc=0 sp=0' "$tmp/stderr"
expect_status 3 env MACHINA_CXX=/dev/null/machina-c++ "$M" run "$p" "$src" --tier opt --fuel 0
grep 'status=yielded .*pc=0 steps=0' "$tmp/stdout"
printf '1/0\n' > "$tmp/trap.calc"
expect_status 1 "$M" run "$p" "$tmp/trap.calc" --tier ref
grep 'status=trapped .*error=divide-by-zero' "$tmp/stdout"

project_dir="$tmp/relative project"
mkdir "$project_dir"
cp examples/calc/* "$project_dir/"
expect_status 0 "$M" check "$project_dir/project.mvm"
grep 'checked Calc' "$tmp/stdout"
printf 'project { machine = "machine.mstate"; grammar = "syntax.mgram"; }\n' > "$project_dir/missing.mvm"
expect_status 2 "$M" check "$project_dir/missing.mvm"
grep 'missing.mvm: missing manifest key lowering' "$tmp/stderr"
printf 'project { machine = "machine.mstate\000junk"; }\n' > "$project_dir/nul.mvm"
expect_status 2 "$M" check "$project_dir/nul.mvm"
grep 'nul.mvm: invalid path for machine' "$tmp/stderr"
printf 'machine\n' > "$project_dir/machine.mstate"
expect_status 2 "$M" check "$project_dir/project.mvm"
grep 'project.mvm: .*machine.mstate:' "$tmp/stderr"
echo "PASS CLI integration"
