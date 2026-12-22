#!/bin/sh
set -eu

. ./tests/parity.sh

mkdir -p "$tmp/run/tree/sub" "$tmp/run/empty"
printf 'zz' > "$tmp/run/tree/z"
printf 'abc' > "$tmp/run/tree/sub/leaf"
ln -s . "$tmp/run/tree/loop"
ln -s absent "$tmp/run/tree/broken"

spec=$PWD/examples/walk.smx
emit_and_compile "$spec"
"$synthmx" synth "$spec" > "$tmp/term"
grep -Fxq 'listing(walk())' "$tmp/term"
: > "$tmp/input"
: > "$tmp/expected.err"
printf 'broken\nloop\nsub\nsub/leaf\nz\n' > "$tmp/expected.out"
parity "$spec" 0
: > "$tmp/expected.out"
parity "$spec" 0 empty
deep=deep
level=0
while [ "$level" -lt 65 ]; do
    deep=$deep/d
    level=$((level + 1))
done
mkdir -p "$tmp/run/$deep"
printf 'walk_names: walk depth limit exceeded (64)\n' > "$tmp/expected.err"
parity "$spec" 1 deep
: > "$tmp/expected.err"

spec=$tmp/kind.smx
cat > "$spec" <<'EOF'
version 2;
program kind {
    cli { stdin; directory path = "tree"; }
    capabilities { metadata; }
    grammar {
        path: Bytes = stdin();
        output: Bytes = "file" | file_kind(path);
    }
    synthesize output;
    fixture link {
        input: "broken";
        filesystem {
            directory "tree" = ["broken"];
            symlink "tree/broken";
        }
        stdout: "symlink";
    }
    fixture regular {
        input: "sub/leaf";
        filesystem {
            directory "tree" = ["sub"];
            directory "tree/sub" = ["leaf"];
            file "tree/sub/leaf" = 3;
        }
        stdout: "file";
    }
}
EOF
emit_and_compile "$spec"
printf 'broken' > "$tmp/input"
printf 'symlink' > "$tmp/expected.out"
parity "$spec" 0
printf 'sub/leaf' > "$tmp/input"
printf 'file' > "$tmp/expected.out"
parity "$spec" 0
printf 'sub' > "$tmp/input"
printf 'directory' > "$tmp/expected.out"
parity "$spec" 0

spec=$tmp/size.smx
cat > "$spec" <<'EOF'
version 2;
program bytes {
    cli { stdin; directory path = "tree"; }
    capabilities { metadata; }
    grammar {
        path: Bytes = stdin();
        length: Count = size(path) | file_size(path);
        output: Bytes = decimal(length);
    }
    synthesize output;
    fixture contents {
        input: "sub/leaf";
        filesystem {
            directory "tree" = ["sub"];
            directory "tree/sub" = ["leaf"];
            file "tree/sub/leaf" = 3;
        }
        stdout: "3";
    }
    fixture nonregular {
        input: "broken";
        filesystem {
            directory "tree" = ["broken"];
            symlink "tree/broken";
        }
        stderr: "bytes: not a regular file: broken\n";
        status: 1;
    }
    fixture linked_parent {
        input: "loop/z";
        filesystem {
            directory "tree" = ["loop", "z"];
            symlink "tree/loop";
            file "tree/z" = 2;
        }
        stderr: "bytes: symlink ancestor: loop\n";
        status: 1;
    }
    fixture missing_child {
        input: "sub/absent";
        filesystem {
            directory "tree" = ["sub"];
            directory "tree/sub" = [];
        }
        stderr: "bytes: path not found: sub/absent\n";
        status: 1;
    }
    fixture invalid_path {
        input: "sub/../z";
        filesystem { directory "tree" = []; }
        stderr: "bytes: invalid relative path\n";
        status: 1;
    }
}
EOF
emit_and_compile "$spec"
printf 'sub/leaf' > "$tmp/input"
printf '3' > "$tmp/expected.out"
parity "$spec" 0
: > "$tmp/expected.out"
printf 'broken' > "$tmp/input"
printf 'bytes: not a regular file: broken\n' > "$tmp/expected.err"
parity "$spec" 1
printf 'loop/z' > "$tmp/input"
printf 'bytes: symlink ancestor: loop\n' > "$tmp/expected.err"
parity "$spec" 1
printf 'sub/absent' > "$tmp/input"
printf 'bytes: path not found: sub/absent\n' > "$tmp/expected.err"
parity "$spec" 1
printf 'sub/../z' > "$tmp/input"
printf 'bytes: invalid relative path\n' > "$tmp/expected.err"
parity "$spec" 1

sed '/capabilities/d' "$spec" > "$tmp/invalid.smx"
reject 'metadata' < "$tmp/invalid.smx"
sed 's/capabilities { traversal; }/capabilities { metadata; }/' examples/walk.smx \
    > "$tmp/invalid.smx"
reject 'traversal' < "$tmp/invalid.smx"
sed 's/capabilities { metadata; }/capabilities { metadata; metadata; }/' "$spec" \
    > "$tmp/invalid.smx"
reject 'duplicate capability metadata' < "$tmp/invalid.smx"
sed '/file "tree\/sub\/leaf"/a\            symlink "tree/sub/leaf";' "$spec" \
    > "$tmp/invalid.smx"
reject 'duplicate filesystem path (fixture contents)' < "$tmp/invalid.smx"

reject 'capabilities require a cli directory binding' <<'EOF'
version 2;
program unsupported {
    cli { stdin; }
    capabilities { metadata; }
    grammar { output: Bytes = ""; }
    synthesize output;
    fixture empty { stdout: ""; }
}
EOF
