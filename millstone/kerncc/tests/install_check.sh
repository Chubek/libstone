#!/bin/sh
# Run after a staged install: install_check.sh STAGED_PREFIX JSON_INCLUDE
set -eu
prefix=$1
json=$2
tmp=$(mktemp -d "${TMPDIR:-/tmp}/kerncc-install-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cat > "$tmp/test.c" <<'EOF'
#include <kerncc/kerncc.h>
#include <string.h>
int main(void) {
    kerncc_context *c = kerncc_create(KERNCC_ONE_AND_DONE);
    char error[64];
    if (!c || kerncc_export(c, "") ||
        kerncc_error_copy(c, error, sizeof error) < 2 ||
        !strstr(error, "invalid export")) return 1;
    kerncc_destroy(c);
    return 0;
}
EOF
cat > "$tmp/test.cpp" <<'EOF'
#include <kerncc/kerncc.hpp>
int main() {
    auto p = millstone::kerncc::Parameters::ever_lasting();
    return !p.collect_analysis;
}
EOF
${CC:-cc} -std=c11 -I"$prefix/include" "$tmp/test.c" -L"$prefix/lib" \
    -lkerncc -Wl,-rpath,"$prefix/lib" -o "$tmp/test-c"
${CXX:-c++} -std=c++20 -I"$prefix/include" -I"$json" "$tmp/test.cpp" \
    -L"$prefix/lib" -lkerncc -Wl,-rpath,"$prefix/lib" -o "$tmp/test-cpp"
"$tmp/test-c"
"$tmp/test-cpp"
printf 'int add(int a, int b) { return a + b; }\n' > "$tmp/input.h"
"$prefix/bin/kerncc" "$tmp/input.h" -o "$tmp/output.krnir"
"$prefix/bin/kernir" verify "$tmp/output.krnir"
echo "staged install: C, C++, CLI compile and verify passed"
