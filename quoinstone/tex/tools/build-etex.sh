#!/bin/sh
set -eu

quoin_tex=$(pwd -P)
build=$quoin_tex/build-etex
mkdir -p "$build"
stage=$(mktemp -d "$build/.stage.XXXXXX")
trap 'rm -rf "$stage"' 0
trap 'exit 1' HUP INT TERM

cd "$stage"
tar -xJf "$quoin_tex/vendor/pdftex-77a4817.tar.xz"
if ! ./pdftex-source/build-pdftex.sh CFLAGS=-O2 CXXFLAGS=-O2 >build.log 2>&1; then
    cat build.log >&2
    exit 1
fi

quoin_compiler=$stage/compiler
mkdir -p "$quoin_compiler/runtime" "$stage/format"
cp build-pdftex/texk/web2c/pdftex "$quoin_compiler/pdftex"
tar -xJf "$quoin_tex/vendor/latex-texlive-2025.tar.xz" -C "$quoin_compiler/runtime"

# The built format must depend only on the assets shipped with this compiler.
unset TEXINPUTS TEXFONTS TFMFONTS TEX82OUTLINES
. "$quoin_tex/tools/etex-env.sh"
cd "$stage/format"
if ! "$quoin_compiler/pdftex" -ini -etex -progname=latex -jobname=latex \
    -no-shell-escape -no-mktex=tex -no-mktex=tfm -no-mktex=fmt \
    -interaction=nonstopmode -halt-on-error latex.ini </dev/null >bootstrap.log 2>&1; then
    cat bootstrap.log >&2
    exit 1
fi
mv latex.fmt "$quoin_compiler/latex.fmt"

if [ -d "$build/compiler" ]; then
    mv "$build/compiler" "$stage/previous"
fi
if ! mv "$quoin_compiler" "$build/compiler"; then
    if [ -d "$stage/previous" ]; then
        mv "$stage/previous" "$build/compiler"
    fi
    exit 1
fi
printf '%s\n' "Built bundled e-TeX compiler and LaTeX format."
