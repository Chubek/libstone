#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
CC=${CC:-cc}
CXX=${CXX:-c++}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
warnings='-Wall -Wextra -Wpedantic -Werror -Ikernels'
flags="-std=c11 $warnings"
cxxflags="-std=c++11 $warnings"
: > "$work/all.cpp"
for h in kernels/mulib-scrape-*.h kernels/mulib-crawl-scheduler.h kernels/mulib-crawl-persistence.h; do
  case "$h" in *scrape-metadata.h|*scrape-readable.h|*scrape-rule.h|*scrape-schema.h|*scrape-table.h) continue;; esac
  printf '#include "%s"\n' "${h#kernels/}" > "$work/one.c"
  cat "$work/one.c" >> "$work/all.cpp"
  "$CXX" $cxxflags ${CXXFLAGS:-} -fsyntax-only -x c++ "$work/one.c"
  printf 'int main(void) { return 0; }\n' >> "$work/one.c"
  "$CC" $flags ${CFLAGS:-} "$work/one.c" -pthread -lm -o "$work/one"
done
"$CXX" $cxxflags ${CXXFLAGS:-} -fsyntax-only "$work/all.cpp"
"$CXX" $cxxflags ${CXXFLAGS:-} -fsyntax-only tests/test_selector_declarations_12.cpp
for f in tests/test-scrape-*.c tests/test-crawl-scheduler-worker08.c \
         tests/test-robots-pattern-worker11.c tests/test_selector_grammar_12.c; do
  "$CC" $flags ${CFLAGS:-} "$f" -pthread -lm -o "$work/test"
  "$work/test"
done
"$CXX" $cxxflags ${CXXFLAGS:-} tests/test-scrape-kit.cpp -pthread -lm -o "$work/test-cxx"
"$work/test-cxx"

check_abi() {
  "$CC" $flags ${CFLAGS:-} -c "$1" -o "$work/implementation.o"
  "$CXX" $cxxflags ${CXXFLAGS:-} "$2" "$work/implementation.o" -pthread -lm -o "$work/test-cxx"
  "$work/test-cxx"
}
check_abi tests/scrape-federated-worker10-abi.c tests/scrape-federated-worker10-abi.cpp
check_abi tests/crawl-scheduler-worker08-extern.c tests/test-crawl-scheduler-worker08.cpp
check_abi tests/scrape-provenance-worker07-export.c tests/test-scrape-provenance-worker07-cxx.cpp
