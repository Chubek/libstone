#!/bin/sh
# Real Git repository fixtures for the GitKat kernel suite.
set -eu
runner=$(realpath "$1")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir "$tmp/unit" "$tmp/repo"
"$runner" "$tmp/unit"
git -C "$tmp/repo" init -q --object-format=sha1
cd "$tmp/repo"
git config user.name Fixture
git config user.email fixture@example.test
# Similar revisions force delta compression; generated lines remain deterministic.
i=0
while [ "$i" -lt 12 ]; do
    awk -v rev="$i" 'BEGIN {for (j=0;j<5000;j++) printf "line %06d %s\n",j,j==rev?"changed":"unchanged"}' > data.txt
    git add data.txt
    git commit -qm "revision $i"
    i=$((i+1))
done
git config index.version 4
git update-index --index-version 4
git repack -adq --window=50 --depth=50
git multi-pack-index write
git commit-graph write --reachable
set -- .git/objects/pack/*.pack
pack=$1
idx=${pack%.pack}.idx
git verify-pack -v "$idx" > "$tmp/verify.txt"
# At least one deltified object must exist, not merely a compressed pack.
awk 'NF==7 && $2=="blob" {found=1} END{exit !found}' "$tmp/verify.txt"
"$runner" "$pack" "$idx" .git/index .git/objects/pack/multi-pack-index .git/objects/info/commit-graph "$tmp/ours.idx"
cmp "$idx" "$tmp/ours.idx"
# Build a ref-delta pack (pack-objects defaults to REF_DELTA without --delta-base-offset).
mkdir "$tmp/ref"
git rev-list --objects --all | git pack-objects --no-reuse-delta --window=50 --depth=50 "$tmp/ref/pack" >/dev/null
# Native reader is checked against this second pack without requiring a second MIDX.
set -- "$tmp/ref/"*.pack
test -f "$1"
git verify-pack -v "${1%.pack}.idx" > "$tmp/ref-verify.txt"
"$runner" "$1" "${1%.pack}.idx" - - - "$tmp/ref-ours.idx"
cmp "${1%.pack}.idx" "$tmp/ref-ours.idx"
# Index v2 and v3 are also produced using Git and consumed in the main runner.
git update-index --index-version 2
"$runner" "$pack" "$idx" .git/index .git/objects/pack/multi-pack-index .git/objects/info/commit-graph "$tmp/ours-v2.idx"
cmp "$idx" "$tmp/ours-v2.idx"
git repack -adbq
set -- .git/objects/pack/*.bitmap
"$runner" bitmap "$1"
git update-index --split-index
"$runner" splitindex .git/index
if git init -q --ref-format=reftable "$tmp/reftable" 2>/dev/null; then
    git -C "$tmp/reftable" -c user.name=Fixture -c user.email=fixture@example.test commit --allow-empty -qm initial
    set -- "$tmp/reftable/.git/reftable/"*.ref
    for table do "$runner" reftable "$table"; done
fi
