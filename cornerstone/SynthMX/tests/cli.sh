#!/bin/sh
set -eu

. ./tests/parity.sh

mkdir "$tmp/run" "$tmp/run/--everything"
name_newline='line
break'
name_tab=$(printf 'tab\tname')
name_byte=$(printf '\377')
touch "$tmp/run/$name_newline" "$tmp/run/$name_tab" "$tmp/run/$name_byte" \
      "$tmp/run/.hidden" "$tmp/run/--everything/photo"

spec=$PWD/examples/list-cli.smx
emit_and_compile "$spec"
"$synthmx" synth "$spec" > "$tmp/term"
grep -Fxq 'listing(sort(visible(entries(), all())))' "$tmp/term"

: > "$tmp/input"
: > "$tmp/expected.err"
printf '%s\n' '--everything' "$name_newline" "$name_tab" "$name_byte" > "$tmp/expected.out"
parity "$spec" 0
printf '%s\n' '--everything' '.' '..' '.hidden' "$name_newline" "$name_tab" "$name_byte" \
    > "$tmp/expected.out"
parity "$spec" 0 . -A
parity "$spec" 0 --everything
printf 'photo\n' > "$tmp/expected.out"
parity "$spec" 0 -- --everything

: > "$tmp/expected.out"
printf 'list_names: directory not found: absent\n' > "$tmp/expected.err"
parity "$spec" 1 absent
printf 'list_names: unknown option --all\n' > "$tmp/expected.err"
parity "$spec" 2 --all absent

# Required path and stdin can be declared together; failures bypass the term.
spec=$tmp/required.smx
cat > "$spec" <<'EOF'
version 2;
program copy_input {
    cli { directory path; stdin; }
    grammar { output: Bytes = "" | stdin(); }
    synthesize output;
    fixture copy {
        args: ["."];
        filesystem { directory "." = []; }
        input: "a\0b";
        stdout: "a\0b";
    }
    fixture no_path {
        stderr: "copy_input: missing argument path\n";
        status: 2;
    }
}
EOF
emit_and_compile "$spec"
printf 'a\000b' > "$tmp/input"
cp "$tmp/input" "$tmp/expected.out"
: > "$tmp/expected.err"
parity "$spec" 0 .
: > "$tmp/expected.out"
printf 'copy_input: missing argument path\n' > "$tmp/expected.err"
parity "$spec" 2

# A mismatch in either result channel or status rejects the entire scenario.
for change in 's/status: 2/status: 1/' 's/missing argument path/wrong diagnostic/' \
              's/stdout: "a\\0b"/stdout: "wrong"/'; do
    sed "$change" "$spec" > "$tmp/mismatch.smx"
    if "$synthmx" synth "$tmp/mismatch.smx" > "$tmp/stdout" 2> "$tmp/stderr"; then
        printf 'expected scenario mismatch to prevent synthesis (%s)\n' "$change" >&2
        exit 1
    fi
    grep -Fq 'reachable grammar fixed point' "$tmp/stderr"
done

reject 'duplicate option alias' <<'EOF'
version 2;
program bad { cli { option all = ["-a", "-a"]; } }
EOF

reject 'duplicate directory path (fixture repeated)' <<'EOF'
version 2;
program bad {
    cli { directory path; }
    fixture repeated { filesystem { directory "." = []; directory "." = []; } }
}
EOF

reject 'at most 255 (fixture overflow)' <<'EOF'
version 2;
program bad { cli {} fixture overflow { status: 256; } }
EOF

reject 'operation entries requires a directory input' <<'EOF'
version 2;
program bad {
    cli { stdin; }
    grammar { names: Names = entries(); out: Bytes = listing(names); }
    synthesize out;
    fixture a { stdout: ""; }
}
EOF
