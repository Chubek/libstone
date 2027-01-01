#!/bin/sh
set -eu
tilly=$1
cc=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

cat >"$tmp/program.tly" <<'TILLY'
G:Declare(Program, type: CLI, specs: YAML) {
  $schema: "CLISpecs.schema.json@v1"
  name: "AOT fixture"
};
G:Import(Proc){std.imperative.proc};
G:Import(Expr){std.expr.arithmetic};
G:SymbolPack(scope: global){symbols.literals.string};
Proc:Define(name: arithmetic) {
  Proc:Returns(type: Number);
  Proc:Let(name: result) { Expr:Eval{-(2 + 3) * 7 - -4 + +2}; };
  Proc:Return{result};
};
Proc:Define(name: wide) {
  Proc:Returns(type: "Number");
  Proc:Return { Expr:Eval{9223372036854775807 + 1}; };
};
Proc:Define(name: sixth) {
  Proc:Param(name: a, type: Number);
  Proc:Param(name: b, type: Number);
  Proc:Param(name: c, type: Number);
  Proc:Param(name: d, type: Number);
  Proc:Param(name: e, type: Number);
  Proc:Param(name: f, type: Number);
  Proc:Returns(type: Number);
  Proc:Return{f};
};
TILLY
awk 'BEGIN {
    print "Proc:Define(name: many) {"
    print "Proc:Returns(type: Number);"
    printf "Proc:Return { Expr:Eval{1"
    for (i = 2; i <= 96; ++i) printf " + %d", i
    print "}; }; };"
}' >>"$tmp/program.tly"

"$tilly" check "$tmp/program.tly" >"$tmp/check"
for proc in arithmetic wide many sixth; do
    "$tilly" compile "$tmp/program.tly" "$proc" -o "$tmp/$proc.o"
done

cat >"$tmp/constant.c" <<'C'
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

extern int64_t tilly_aot_entry(void);

int main(void) {
    printf("%" PRId64 "\n", tilly_aot_entry());
    return 0;
}
C
for proc in arithmetic wide many; do
    "$cc" "$tmp/constant.c" "$tmp/$proc.o" -o "$tmp/$proc"
    "$tmp/$proc" >"$tmp/native"
    "$tilly" run "$tmp/program.tly" "$proc" >"$tmp/interpreted"
    cmp "$tmp/native" "$tmp/interpreted"
done

cat >"$tmp/args.c" <<'C'
#include <stdint.h>

extern int64_t tilly_aot_entry(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t);

int main(void) {
    return tilly_aot_entry(1, 2, 3, 4, 5, INT64_MIN) != INT64_MIN;
}
C
"$cc" "$tmp/args.c" "$tmp/sixth.o" -o "$tmp/sixth"
"$tmp/sixth"

reject() {
    if "$tilly" compile "$@" >"$tmp/stdout" 2>"$tmp/stderr"; then
        echo "unexpected compilation success: $*" >&2
        exit 1
    fi
    test -s "$tmp/stderr"
}
reject "$tmp/program.tly" missing -o "$tmp/rejected.o"
grep -F "unknown procedure 'missing'" "$tmp/stderr" >/dev/null
test ! -e "$tmp/rejected.o"

# An unsupported top-level statement must neither execute nor replace an object.
cp "$tmp/program.tly" "$tmp/effects.tly"
printf 'G:System{touch %s};\n' "$tmp/touched" >>"$tmp/effects.tly"
cp "$tmp/arithmetic.o" "$tmp/prior.o"
reject "$tmp/effects.tly" arithmetic -o "$tmp/arithmetic.o"
grep -F "unsupported top-level form 'G:System'" "$tmp/stderr" >/dev/null
test ! -e "$tmp/touched"
cmp "$tmp/arithmetic.o" "$tmp/prior.o"

sed 's/(2 + 3)/(2 \/ 3)/' "$tmp/program.tly" >"$tmp/floating.tly"
reject "$tmp/floating.tly" arithmetic -o "$tmp/rejected.o"
sed 's/Proc:Return{result}/Proc:Return{42}/' "$tmp/program.tly" >"$tmp/bare.tly"
reject "$tmp/bare.tly" arithmetic -o "$tmp/rejected.o"
sed '/name: "AOT fixture"/a\  sandbox: [{when: always, wrapper: example}]' \
    "$tmp/program.tly" >"$tmp/sandbox.tly"
reject "$tmp/sandbox.tly" arithmetic -o "$tmp/rejected.o"
grep -F 'declared sandbox' "$tmp/stderr" >/dev/null
test ! -e "$tmp/rejected.o"
cp "$tmp/program.tly" "$tmp/prior.tly"
reject "$tmp/program.tly" arithmetic -o "$tmp/program.tly"
cmp "$tmp/program.tly" "$tmp/prior.tly"
