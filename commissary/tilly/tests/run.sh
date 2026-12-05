#!/bin/sh
set -eu
tilly=$1
root=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
heading=$root/examples/Heading.tly
markdown=$root/examples/MD2HTML.tly
reject() {
    pattern=$1
    shift
    if "$@" >"$tmp/stdout" 2>"$tmp/stderr"; then
        echo "unexpected success: $*" >&2
        exit 1
    fi
    grep -F "$pattern" "$tmp/stderr" >/dev/null || { cat "$tmp/stderr" >&2; exit 1; }
}
"$tilly" check "$heading"
"$tilly" check "$markdown"
printf '# Hello\n' >"$tmp/one"
printf '## Bye & <ok>\n' >"$tmp/two"
printf '<h1>Hello</h1>\n<h2>Bye &amp; &lt;ok&gt;</h2>\n' >"$tmp/want"
"$tilly" run "$heading" heading "$tmp/one" "$tmp/two" >"$tmp/got"
cmp "$tmp/want" "$tmp/got"
printf 'plain **bold**\n\n- a\n- b\n' >"$tmp/mixed"
printf '<p>plain <strong>bold</strong></p><ul><li>a</li><li>b</li></ul>\n' >"$tmp/want"
"$tilly" run "$markdown" parseMarkdown "$tmp/mixed" >"$tmp/got"
cmp "$tmp/want" "$tmp/got"
reject 'ParseError' "$tilly" run "$heading" heading "$tmp/mixed"
reject 'cannot open' "$tilly" run "$heading" heading "$tmp/missing"
reject 'unknown procedure' "$tilly" run "$heading" missing "$tmp/one"
sed 's/std.parsers.peg/std.parsers.unknown/' "$heading" >"$tmp/bad"
reject 'unknown module' "$tilly" check "$tmp/bad"
sed 's/Grammar:Sequence/Grammar:Missing/' "$heading" >"$tmp/bad"
reject 'unknown form' "$tilly" check "$tmp/bad"
sed 's/Grammar:End;/Grammar:Ref{Missing};/' "$heading" >"$tmp/bad"
reject 'undefined rule' "$tilly" check "$tmp/bad"
sed 's/MarkupIR:Text{text}/MarkupIR:Text{unknown}/' "$heading" >"$tmp/bad"
reject 'unbound action value' "$tilly" check "$tmp/bad"
printf 'G:Import(Broken){' >"$tmp/bad"
reject 'syntax error at byte' "$tilly" check "$tmp/bad"
systems=$root/examples/Systems.tly
"$tilly" check "$systems"
printf '%s\n' 3 3 '(tilly (systems programming))' 14 >"$tmp/want"
"$tilly" run "$systems" >"$tmp/got"
cmp "$tmp/want" "$tmp/got"
"$tilly" run "$systems" pid | tail -n 1 | grep -Ex '[1-9][0-9]*' >/dev/null

cat >"$tmp/test.c" <<'C'
int tilly_test_symbol(void) { return 42; }
C
${CC:-cc} -shared -fPIC "$tmp/test.c" -o "$tmp/test.so"
cat >"$tmp/system.tly" <<EOF_TLY
G:Import(Fd){std.system.fd};
G:Import(Dl){std.system.dynamic};
G:Import(Env){std.system.env};
G:Import(Proc){std.imperative.proc};
G:LoadLib(name: Test){$tmp/test.so};
Dl:HasSymbol(library: Test){tilly_test_symbol};
Dl:HasSymbol(library: Test){tilly_symbol_missing};
G:Exec{printf '%s\\n' 'direct exec'};
G:System{exit 7};
Env:Get{TILLY_TEST_ENV};
Proc:Define(name: read_file) {
  Proc:Returns(type: String);
  Proc:Let(name: fd) { Fd:Open{$tmp/one}; };
  Proc:Let(name: data) { G:SystemCall(name: read, fd: fd, count: 7); };
  Fd:Close(fd: fd);
  Proc:Return{data};
};
EOF_TLY
"$tilly" check "$tmp/system.tly" >"$tmp/got"
printf 'OK\n' >"$tmp/want"
cmp "$tmp/want" "$tmp/got"
printf '0\ntrue\nfalse\ndirect exec\n0\n7\nvisible\n# Hello\n' >"$tmp/want"
TILLY_TEST_ENV=visible "$tilly" run "$tmp/system.tly" read_file >"$tmp/got"
cmp "$tmp/want" "$tmp/got"
printf 'Expr:Eval{1 +};\n' >"$tmp/bad"
reject 'incomplete expression' "$tilly" check "$tmp/bad"
printf 'G:SystemCall{missing};\n' >"$tmp/bad"
reject 'unknown system call' "$tilly" check "$tmp/bad"
printf 'SExpr:Parse{(one) two};\n' >"$tmp/bad"
reject 'trailing input' "$tilly" check "$tmp/bad"
printf 'G:LoadLib{/%s/absent.so};\n' "$tmp" >"$tmp/bad"
"$tilly" check "$tmp/bad"
reject 'dlopen:' "$tilly" run "$tmp/bad"

printf 'G:System{touch %s};\n' "$tmp/touched" >"$tmp/effects"
"$tilly" check "$tmp/effects"
test ! -e "$tmp/touched"
"$tilly" run "$tmp/effects" >/dev/null
test -f "$tmp/touched"
"$tilly" run "$root/examples/Environment.tly" >"$tmp/got"
printf '12em\n1\n42\n21\n' >"$tmp/want"
cmp "$tmp/want" "$tmp/got"
