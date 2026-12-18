#!/bin/sh
set -eu
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cases=0
testgraph() {
    name=$1
    expected=$2
    shift 2
    file=examples/$name.pask
    ./pask check "$file" >/dev/null
    ./pask compile "$file" -o "$d/graph.pbc"
    ./pask dump "$d/graph.pbc" -o "$d/dump.pask"
    ./pask optimize "$file" -o "$d/optimized.pask"
    ./pask dot "$file" -o "$d/g.dot"
    if command -v dot >/dev/null; then dot -Tsvg "$d/g.dot" >"$d/g.svg"; fi
    for input in "$file" "$d/graph.pbc" "$d/dump.pask" "$d/optimized.pask"; do
        actual=$(./pask run "$input" --workers 4 "$@")
        if [ "$actual" != "$expected" ]; then
            echo "$name from $input expected $expected, got $actual" >&2
            exit 1
        fi
        cases=$((cases + 1))
    done
}
testgraph squares result=84 --x 10 --y 4
testgraph factorial result=265252859812191058636308480000000 --n 30
testgraph factorial result=1 --n 0
testgraph recursive value=40320 --n 8
testgraph series 'result=14
prefixes=[0,1,5]' xs='[1,2,3]'
testgraph series 'result=0
prefixes=[]' xs='[]'
testgraph dense 'Y=[[12,0]]' X='[[1,2]]' W='[[3,4],[5,6]]' b='[-1,-30]'
testgraph memory result=42
testgraph gradient 'result=[2,4,6]' weights='[1,2,3]'
testgraph hello 'Hello, Paskalin!'
testgraph polynomial result=17 x=2
testgraph branch result=0 x=0
testgraph branch result=25 x=4
testgraph composition y=121 x=10
testgraph variant result=3.5 x=3.5
testgraph rewrite y=9 x=9
grep -q 'x -> y' "$d/optimized.pask"
testgraph tensors 'edges=[[-4,-4],[-4,-4]]
peaks=[[5,6],[8,9]]
correlations=[[14,32,50],[32,77,122],[50,122,194]]' image='[[1,2,3],[4,5,6],[7,8,9]]'

fails_with() {
    message=$1
    shift
    if "$@" >/dev/null 2>"$d/error"; then
        echo "expected failure: $*" >&2
        exit 1
    fi
    grep -F -e "$message" "$d/error" >/dev/null || {
        cat "$d/error" >&2
        exit 1
    }
}

# Source and binary streams can pass through the same command pipeline.
./pask compile - -o - <examples/squares.pask >"$d/stream.pbc"
./pask compile examples/squares.pask -o "$d/file.pbc"
cmp "$d/stream.pbc" "$d/file.pbc"
./pask dump - -o - <"$d/stream.pbc" >"$d/stream.pask"
test "$(./pask run - x=10 y=4 <"$d/stream.pask")" = result=84
test "$(./pask run - -o - x=10 y=4 <"$d/stream.pbc")" = result=84
./pask check - -o "$d/stream-check" <"$d/stream.pbc"
test "$(cat "$d/stream-check")" = 'ok: 1 graphs'
fails_with 'stdin is used for debugger commands' ./pask debug - </dev/null
fails_with 'requires an executable output path' ./pask build examples/squares.pask -o -
fails_with 'unknown command inspect' ./pask inspect "$d/missing"
fails_with '--workers expects a positive integer' ./pask run examples/squares.pask --workers 2junk
fails_with '--steps expects a nonnegative integer' ./pask run examples/squares.pask --steps -1
fails_with 'argument x:' ./pask run examples/squares.pask 'x=[' y=4
if [ -c /dev/full ]; then
    fails_with 'write failed: /dev/full' ./pask dump examples/squares.pask -o /dev/full
    fails_with 'write failed: stdout' sh -c './pask dump examples/squares.pask >/dev/full'
fi

printf PBC2 >"$d/version.pbc"
fails_with "$d/version.pbc: PBC byte 3: unsupported version" ./pask check "$d/version.pbc"
printf 'PBC1\004\000\000\000Ma' >"$d/truncated.pbc"
fails_with 'stdin: PBC byte 8: string length exceeds remaining data' ./pask check - <"$d/truncated.pbc"
# Empty entry and rule list, then a variant list containing the same name twice.
printf 'PBC1\000\000\000\000\000\000\000\000\002\000\000\000\001\000\000\000V\001\000\000\000V' >"$d/duplicate.pbc"
fails_with ': duplicate variant V' ./pask check "$d/duplicate.pbc"
cp "$d/stream.pbc" "$d/trailing.pbc"
printf x >>"$d/trailing.pbc"
fails_with ': trailing data' ./pask check "$d/trailing.pbc"

cat >"$d/names.pask" <<'EOF'
graph Main {
    input B$y : i64;
    subgraph A { x : identity; 11 -> x; }
    subgraph B { y : identity; 22 -> y; }
    A$x : identity;
    graph : add;
    33 -> A$x;
    {B$y, B.y} -> graph;
    output scoped : i64;
    output flat : i64;
    output total : i64;
    A.x -> scoped;
    A$x -> flat;
    graph -> total;
}
EOF
cat >"$d/seed.pask" <<'EOF'
graph Keep {
    input a : string;
    input b : string;
    output a_copy : string;
    a -> a_copy;
}
graph Main {
    fold_empty : reduce [graph=Keep, initial="seed"];
    [] -> fold_empty;
    output result : string;
    fold_empty -> result;
}
EOF
for source in "$d/names.pask" "$d/seed.pask"; do
    if [ "$source" = "$d/names.pask" ]; then
        set -- 'B$y=44'
        expected='scoped=11
flat=33
total=66'
    else
        set --
        expected='result="seed"'
    fi
    ./pask compile "$source" -o "$d/roundtrip.pbc"
    ./pask dump "$d/roundtrip.pbc" -o "$d/roundtrip.pask"
    ./pask optimize "$source" -o "$d/roundtrip-opt.pask"
    for input in "$source" "$d/roundtrip.pbc" "$d/roundtrip.pask" "$d/roundtrip-opt.pask"; do
        test "$(./pask run "$input" "$@")" = "$expected"
        cases=$((cases + 1))
    done
done

if ./pask run examples/recursive.pask --n 10 --steps 5 2>"$d/error"; then exit 1;fi
grep -q 'budget' "$d/error"
if ./pask run examples/dense.pask X='[[1,2]]' W='[[1]]' b='[1]' 2>"$d/error"; then exit 1;fi
grep -q 'dimension' "$d/error"
./pask run examples/squares.pask --trace --x 1 --y 2 2>"$d/trace" >/dev/null
grep -q 'prod' "$d/trace"
printf 'nodes\nc\n' | ./pask debug examples/squares.pask x=10 y=4 2>"$d/debug" | grep -q result=84
./pask debug examples/squares.pask x=10 y=4 -o "$d/debug-result" </dev/null 2>"$d/debug"
test "$(cat "$d/debug-result")" = result=84
if [ "$(uname)" = Linux ] && [ -z "${SKIP_LINK:-}" ]; then
    ./pask build examples/squares.pask -o "$d/squares"
    test "$("$d/squares" --x 10 --y 4)" = result=84
fi
echo "$cases CLI executions passed, plus diagnostics and debugger checks"
