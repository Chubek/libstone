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
if ./pask run examples/recursive.pask --n 10 --steps 5 2>"$d/error"; then exit 1;fi
grep -q 'budget' "$d/error"
if ./pask run examples/dense.pask X='[[1,2]]' W='[[1]]' b='[1]' 2>"$d/error"; then exit 1;fi
grep -q 'dimension' "$d/error"
./pask run examples/squares.pask --trace --x 1 --y 2 2>"$d/trace" >/dev/null
grep -q 'prod' "$d/trace"
printf 'nodes\nc\n' | ./pask debug examples/squares.pask x=10 y=4 2>"$d/debug" | grep -q result=84
if [ "$(uname)" = Linux ] && [ -z "${SKIP_LINK:-}" ]; then
    ./pask build examples/squares.pask -o "$d/squares"
    test "$("$d/squares" --x 10 --y 4)" = result=84
fi
echo "$cases CLI executions passed, plus diagnostics and debugger checks"
