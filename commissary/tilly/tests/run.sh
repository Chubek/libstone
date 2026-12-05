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
