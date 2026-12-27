#!/bin/sh
set -eu

profile_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if [ -f "$profile_dir/parser-native" ] && [ -x "$profile_dir/parser-native" ]; then
    exec "$profile_dir/parser-native"
fi

build=$(mktemp -d)
trap 'rm -f -- "$build/parser"; rmdir -- "$build"' EXIT

# These are trusted, shipped parser sources. Standard input is passed only
# to the resulting Tree-sitter driver, never to the host C compiler.
"${CC:-cc}" -std=c11 -O0 -I"$profile_dir/grammar/src" \
    "$profile_dir/tree.c" "$profile_dir/grammar/src/parser.c" \
    "$profile_dir/grammar/src/scanner.c" -ltree-sitter -o "$build/parser"
"$build/parser"
