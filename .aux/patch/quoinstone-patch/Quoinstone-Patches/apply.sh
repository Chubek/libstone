#!/bin/sh
# Run from a libstone worktree with no tracked modifications.
set -eu
bundle=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(git rev-parse --show-toplevel)
base=48804db66e80ecd0348db6cbc50268113c03dad8
mode=${1:-apply}
case "$mode" in apply|--check-only) ;; *) echo 'Usage: apply.sh [--check-only]' >&2; exit 2;; esac
cd "$root"
if ! git diff --quiet || ! git diff --cached --quiet; then
    echo 'Refusing to overwrite tracked worktree or index changes.' >&2; exit 1
fi
if [ "$(git rev-parse HEAD)" != "$base" ]; then
    printf '%s\n' "Note: series targets $base; validating against your actual HEAD." >&2
fi
(cd "$bundle" && sha256sum -c SHA256SUMS)
# Validate the complete ordered series in an alternate index before writing files.
index=$(mktemp "${TMPDIR:-/tmp}/quoin-patch-index.XXXXXXXX")
rm -f "$index"
trap 'rm -f "$index" "$index.lock"' EXIT HUP INT TERM
GIT_INDEX_FILE="$index" git read-tree HEAD
while IFS= read -r patch; do
    GIT_INDEX_FILE="$index" git apply --cached --check "$bundle/$patch"
    GIT_INDEX_FILE="$index" git apply --cached "$bundle/$patch"
done < "$bundle/series"
# In particular, do not overwrite untracked or ignored files with new patch paths.
GIT_INDEX_FILE="$index" git diff --cached --diff-filter=A --name-only HEAD | while IFS= read -r path; do
    if [ -e "$path" ] || [ -L "$path" ]; then
        echo "Refusing to overwrite existing untracked path: $path" >&2; exit 1
    fi
done
printf '%s\n' 'All five patches passed the ordered preflight.'
[ "$mode" != --check-only ] || exit 0
while IFS= read -r patch; do
    git apply --check "$bundle/$patch"
    git apply "$bundle/$patch"
done < "$bundle/series"
printf '%s\n' 'All five patches applied (unstaged). Initialize SheenBidi before building:'
printf '%s\n' 'git submodule update --init --checkout -- third_party/sheenbidi'
