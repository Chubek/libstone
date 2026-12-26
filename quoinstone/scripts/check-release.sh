#!/bin/sh
# Out-of-tree clean release smoke test. No network access or source writes.
# Usage: sh quoinstone/scripts/check-release.sh modern|postscript|make
set -eu
mode=${1:-modern}
case "$mode" in modern|postscript|make) ;; *) echo 'usage: check-release.sh modern|postscript|make' >&2; exit 2;; esac
repo=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
q=$repo/quoinstone
work=$(mktemp -d "${TMPDIR:-/tmp}/quoin-release.XXXXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
if [ "$mode" != postscript ]; then
    # The superproject gitlink, not a floating tag/branch, is the lock.
    expected=$(git -C "$repo" ls-files -s -- third_party/sheenbidi | awk '$1 == "160000" {print $2}')
    dep=$repo/third_party/sheenbidi
    top=$(git -C "$dep" rev-parse --show-toplevel 2>/dev/null || true)
    actual=$(git -C "$dep" rev-parse --verify HEAD 2>/dev/null || true)
    if [ -z "$expected" ] || [ "$top" != "$dep" ] || [ "$actual" != "$expected" ] || [ ! -f "$dep/Source/SheenBidi.c" ]; then
        echo 'Missing or wrong pinned SheenBidi checkout; see quoinstone/RELEASE.md' >&2
        exit 1
    fi
    if [ -n "$(git -C "$repo/third_party/sheenbidi" status --porcelain --untracked-files=normal)" ]; then
        echo 'SheenBidi dependency has uncommitted changes' >&2; exit 1
    fi
fi
if [ "$mode" = make ]; then
    # The legacy Make entry point remains a release gate as well.
    make -C "$q" BUILD="$work/make" -j"$jobs" test
    exit
fi
build=$work/build
prefix=$work/install
relocated=$work/relocated
consumer=$work/consumer
mkdir "$consumer"
if [ "$mode" = modern ]; then
    cmake -S "$q" -B "$build" -DCMAKE_BUILD_TYPE=Release \
        -DQUOINSTONE_BUILD_LEGACY=OFF -DQUOINSTONE_BUILD_POSTSCRIPT=OFF \
        -DQUOINSTONE_ENABLE_CCAMR=ON -DQUOINSTONE_ENABLE_XTL=ON -DQUOINSTONE_ENABLE_QMR=OFF \
        -DQUOINSTONE_ENABLE_ICU=ON -DQUOINSTONE_BUILD_TESTS=ON
    cat > "$consumer/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
project(InstalledQuoin LANGUAGES C CXX)
find_package(Quoinstone CONFIG REQUIRED)
add_executable(consumer main.cpp cabi.c)
target_link_libraries(consumer PRIVATE Quoinstone::TeX Quoinstone::LaTeX Quoinstone::PSMath)
CMAKE
    cat > "$consumer/main.cpp" <<'CPP'
#include <quoinstone/tex.hpp>
#include <quoinstone/latex.hpp>
#include <string>
extern "C" int check_c(void);
int main() {
    quoinstone::tex::Options options;
    options.format = quoinstone::tex::Format::text;
    auto tex = quoinstone::tex::make_engine();
    auto latex = quoinstone::latex::make_engine();
    auto a = tex.compile("Installed document", options);
    auto b = latex.compile("Independent consumer", options);
    return !a || !b || a.bytes.find("Installed document") == std::string::npos ||
           b.bytes.find("Independent consumer") == std::string::npos || !check_c();
}
CPP
    cat > "$consumer/cabi.c" <<'C'
#include <quoinstone/tex_c.h>
#include <string.h>
int check_c(void) {
    quointex_v1_engine *engine = 0;
    quointex_v1_result *result = 0;
    const char input[] = "C ABI smoke";
    int ok = quointex_v1_abi_version() == QUOINSTONE_TEX_C_ABI_VERSION &&
             quointex_v1_engine_create(&engine) == QUOINTEX_V1_OK &&
             quointex_v1_compile(engine, input, strlen(input), QUOINTEX_V1_TEXT, &result) == QUOINTEX_V1_OK &&
             quointex_v1_result_size(result) >= strlen(input);
    if (result) quointex_v1_result_destroy(result);
    if (engine) quointex_v1_engine_destroy(engine);
    return ok;
}
C
else
    cmake -S "$q/postscript" -B "$build" -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTING=ON -DPOSTSCRIPT_BUILD_CLI=ON -DPOSTSCRIPT_BUILD_REPL=OFF \
        -DPOSTSCRIPT_ENABLE_TYPE1=ON
    cat > "$consumer/CMakeLists.txt" <<'CMAKE'
cmake_minimum_required(VERSION 3.20)
project(InstalledQuoinPS LANGUAGES CXX)
find_package(QuoinstonePostscript CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE Quoinstone::Postscript)
CMAKE
    cat > "$consumer/main.cpp" <<'CPP'
#include <postscript/interpreter.hpp>
int main() {
    auto result = quoinstone::postscript::evaluate("6 7 mul");
    return !result.error.empty() || result.stack != "42";
}
CPP
fi
cmake --build "$build" --parallel "$jobs"
ctest --test-dir "$build" --output-on-failure --timeout 120
cmake --install "$build" --prefix "$prefix"
mv "$prefix" "$relocated"
cmake -S "$consumer" -B "$work/consumer-build" -DCMAKE_PREFIX_PATH="$relocated" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/consumer-build" --parallel "$jobs"
(cd "$work" && "$work/consumer-build/consumer")
if [ "$mode" = modern ]; then
    printf '%s\n' 'Relocated release document.' > "$work/input.tex"
    test -f "$relocated/share/quoinstone/texlib/cmr10.tfm"
    (cd "$work" && "$relocated/bin/quointex" --texlib "$relocated/share/quoinstone/texlib" -f text -o output.txt input.tex)
    grep -F 'Relocated release document.' "$work/output.txt"
    (cd "$work" && "$relocated/bin/quointex" --texlib "$relocated/share/quoinstone/texlib" -f pdf -o output.pdf input.tex)
    test "$(head -c 5 "$work/output.pdf")" = '%PDF-'
else
    test "$(printf '%s\n' '6 7 mul' | "$relocated/bin/quoin-ps")" = '42'
    printf '%s\n' 'newpath 10 10 moveto 100 100 lineto stroke showpage' | "$relocated/bin/quoin-ps" --pdf > "$work/output.pdf"
    test "$(head -c 5 "$work/output.pdf")" = '%PDF-'
fi
if command -v pdfinfo >/dev/null 2>&1; then pdfinfo "$work/output.pdf" >/dev/null; fi
printf 'Release gate (%s) passed\n' "$mode"
