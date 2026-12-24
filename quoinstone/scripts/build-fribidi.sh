#!/bin/sh
set -eu

archive=$1
output=$2
make_command=$3
compiler=$4
base=$(dirname "$output")
mkdir -p "$base"
stage=$(mktemp -d "$base/.fribidi-build.XXXXXX")
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM

tar -xJf "$archive" -C "$stage"
source=$stage/fribidi-1.0.16
if ! (
    cd "$source"
    ./configure --disable-shared --enable-static --disable-docs CC="$compiler" CFLAGS="-O2 -fPIC" &&
    "$make_command" -C lib -j2
) >"$stage/build.log" 2>&1; then
    cat "$stage/build.log" >&2
    exit 1
fi

mkdir -p "$base/include"
cp "$source"/lib/fribidi*.h "$base/include/"
"$compiler" -nostdlib -r -Wl,--whole-archive "$source/lib/.libs/libfribidi.a" \
    -Wl,--no-whole-archive -o "$stage/fribidi.o"
mv "$stage/fribidi.o" "$output"
