#!/bin/sh
set -eu

archive=$1
output=$2
make_command=$3
jobs=$4

mkdir -p "$(dirname "$output")"
stage=$(mktemp -d "$(dirname "$output")/.etex-build.XXXXXX")
trap 'rm -rf "$stage"' EXIT
trap 'exit 1' HUP INT TERM

tar -xJf "$archive" -C "$stage"
source=$stage/pdftex-source/src
mkdir "$stage/build"
if ! (
    cd "$stage/build"
    # Web2C supplies pregenerated lexer and parser sources.
    touch "$source/texk/web2c/web2c/web2c-lexer.c" "$source/texk/web2c/web2c/web2c-parser.c" \
        "$source/texk/web2c/web2c/web2c-parser.h"
    CONFIG_SHELL=/bin/bash "$source/configure" \
        --without-x --disable-shared --disable-all-pkgs --enable-web2c --enable-pdftex \
        --disable-synctex --disable-poppler --enable-native-texlive-build \
        --enable-cxx-runtime-hack --without-system-kpathsea --without-system-xpdf \
        --without-system-libpng --without-system-zlib --without-system-teckit \
        --without-system-harfbuzz --without-system-icu --without-system-graphite2 \
        --without-system-cairo --without-system-freetype2 --without-system-gd \
        --without-system-gmp --without-system-libgs --without-system-libpaper \
        --without-system-mpfi --without-system-mpfr --without-system-pixman \
        --without-system-poppler --without-system-potrace --without-system-ptexenc \
        --without-system-zziplib --without-system-luajit \
        CFLAGS=-O2 CXXFLAGS=-O2 &&
    "$make_command" -C libs -j "$jobs" &&
    "$make_command" -C texk -j "$jobs" recurse CONF_SUBDIRS=kpathsea MAKE_SUBDIRS=kpathsea &&
    "$make_command" -C texk recurse CONF_SUBDIRS=web2c MAKE_SUBDIRS=web2c AM_MAKEFLAGS="-o all" &&
    "$make_command" -C texk/web2c -j "$jobs" pdftex
) >"$stage/build.log" 2>&1; then
    cat "$stage/build.log" >&2
    exit 1
fi

mv "$stage/build/texk/web2c/pdftex" "$output"
