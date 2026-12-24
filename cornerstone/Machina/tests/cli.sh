#!/bin/sh
set -eu
M=./build/machina
p=examples/calc/project.mvm
src=examples/calc/demo.calc
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
"$M" check "$p" | grep 'checked Calc'
"$M" derive "$p" | grep 'MUL() stack 2 -> 1'
"$M" ast "$p" "$src" | grep 'Integer'
"$M" build "$p" "$src" -o "$tmp/calc.mbc"
"$M" verify "$p" "$tmp/calc.mbc" --bytecode | grep verified
"$M" disasm "$p" "$tmp/calc.mbc" --bytecode > "$tmp/calc.asm"
"$M" assemble "$p" "$tmp/calc.asm" -o "$tmp/out.mbc"
cmp "$tmp/out.mbc" "$tmp/calc.mbc"
"$M" export "$p" "$src" -o "$tmp/module.cpp"
c++ -std=c++17 -Iinclude -shared -fPIC "$tmp/module.cpp" -o "$tmp/module.so"
"$M" run "$p" "$tmp/out.mbc" --bytecode --tier ref | grep 'status=halted result=9'
"$M" run "$p" "$src" --tier baseline | grep 'status=halted result=9'
"$M" run "$p" "$src" --tier opt | grep 'status=halted result=9'
"$M" differential "$p" "$src" | grep 'tiers agree'
"$M" profile "$p" "$src" | grep 'MUL 1'
"$M" differential examples/register/project.mvm examples/register/demo.reg | grep 'result=48'
echo "PASS CLI integration"
