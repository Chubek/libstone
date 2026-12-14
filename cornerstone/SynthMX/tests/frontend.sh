#!/bin/sh
set -eu

tmp=$(mktemp -d "${TMPDIR:-/tmp}/synthmx-test.XXXXXX")
trap 'rm -rf "$tmp"' 0

emit_and_compile() {
    ./synthmx emit "$1" > "$tmp/program.cpp"
    ${CXX:-c++} -std=c++20 -Wall -Wextra -Wpedantic -Werror -Iinclude \
        "$tmp/program.cpp" -o "$tmp/program"
}

reject() {
    location=$1
    diagnostic=$2
    cat > "$tmp/bad.smx"
    if ./synthmx check "$tmp/bad.smx" > "$tmp/stdout" 2> "$tmp/stderr"; then
        printf 'expected check to fail for:\n' >&2
        cat "$tmp/bad.smx" >&2
        exit 1
    fi
    if ! grep -Fq "bad.smx:$location:" "$tmp/stderr" ||
       ! grep -Fq "$diagnostic" "$tmp/stderr"; then
        cat "$tmp/stderr" >&2
        exit 1
    fi
}

for spec in examples/cat.smx examples/ls.smx examples/wc.smx examples/pad.smx; do
    ./synthmx check "$spec"
    ./synthmx synth "$spec" > "$tmp/result"
    grep -Fq 'found (finite examples)' "$tmp/result"
done

printf 'one\ntwo\n' > "$tmp/input"
printf '2\n' > "$tmp/expected"
emit_and_compile examples/wc.smx
"$tmp/program" < "$tmp/input" > "$tmp/native"
cmp "$tmp/expected" "$tmp/native"

printf 'a\000b\n' > "$tmp/input"
printf 'a\000b\n\n\n' > "$tmp/expected"
emit_and_compile examples/pad.smx
./synthmx run examples/pad.smx < "$tmp/input" > "$tmp/interpreted"
"$tmp/program" < "$tmp/input" > "$tmp/native"
cmp "$tmp/expected" "$tmp/interpreted"
cmp "$tmp/expected" "$tmp/native"

sed 's/depth 2;/depth 1;/' examples/pad.smx > "$tmp/shallow.smx"
if ./synthmx synth "$tmp/shallow.smx" > "$tmp/stdout" 2> "$tmp/stderr"; then
    printf 'expected the depth limit to prevent synthesis\n' >&2
    exit 1
fi
grep -Fq 'grammar depth reached' "$tmp/stderr"

cat > "$tmp/count.smx" <<'EOF'
version 2
program count {
    source stdin;
    grammar {
        count: Count = 0 | 18446744073709551615;
        out: Bytes = decimal(count);
    }
    synthesize out;
    fixture max { input: ""; stdout: "18446744073709551615"; }
}
EOF
printf '18446744073709551615' > "$tmp/expected"
emit_and_compile "$tmp/count.smx"
./synthmx run "$tmp/count.smx" < /dev/null > "$tmp/interpreted"
"$tmp/program" < /dev/null > "$tmp/native"
cmp "$tmp/expected" "$tmp/interpreted"
cmp "$tmp/expected" "$tmp/native"

cat > "$tmp/names.smx" <<'EOF'
version 2;
program names {
    fixture show_all { all: true; names: ["different"]; stdout: "_BYTE_\0f\n"; }
    grammar {
        names: Names = entries() | [".hidden", "_BYTE_\0f"];
        show: Flag = true | false;
        visible: Names = visible(names, show);
        out: Bytes = listing(visible);
    }
    synthesize out;
    source directory;
}
EOF
# Exercise raw high bytes in the spec and binary C++ output including NUL.
byte=$(printf '\377')
LC_ALL=C sed "s/_BYTE_/$byte/g" "$tmp/names.smx" > "$tmp/raw-names.smx"
printf '\377\000f\n' > "$tmp/expected"
emit_and_compile "$tmp/raw-names.smx"
./synthmx run "$tmp/raw-names.smx" "$tmp" > "$tmp/interpreted"
"$tmp/program" "$tmp" > "$tmp/native"
cmp "$tmp/expected" "$tmp/interpreted"
cmp "$tmp/expected" "$tmp/native"

reject 4:3 duplicate <<'EOF'
version 2;
program example {
  source stdin;
  source stdin;
}
EOF

reject 5:11 duplicate <<'EOF'
version 2;
program example {
  source stdin;
  fixture a { input: ""; stdout: ""; }
  fixture a { input: ""; stdout: ""; }
}
EOF

reject 4:34 Bytes <<'EOF'
version 2;
program example {
  source stdin;
  grammar { out: Bytes = newline(n); n: Count = 1; }
  synthesize out;
  fixture a { input: ""; stdout: ""; }
}
EOF

reject 4:35 'duplicate alternative' <<'EOF'
version 2;
program example {
  source stdin;
  grammar { out: Bytes = "" |     ""; }
  synthesize out;
  fixture a { input: ""; stdout: ""; }
}
EOF

reject 5:14 'finite derivation' <<'EOF'
version 2;
program example {
  source stdin;
  grammar { out: Bytes = newline(out); }
  synthesize out;
  fixture a { input: ""; stdout: ""; }
}
EOF

reject 5:12 'unterminated string' <<'EOF'
program example
source stdin
rule out: Bytes = stdin()
synthesize out
case "" => "broken
EOF

reject 5:13 'unknown string escape' <<'EOF'
program example
source stdin
rule out: Bytes = stdin()
synthesize out
case "" => "\q"
EOF
