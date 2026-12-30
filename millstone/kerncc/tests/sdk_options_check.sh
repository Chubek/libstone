#!/bin/sh
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
BUILD=${BUILD:-"$HERE/build"}
CC=${CC:-cc}
CXX=${CXX:-c++}
mkdir -p "$BUILD"
"$CC" -std=c11 -Wall -Wextra -Werror -I"$HERE/include" \
    "$HERE/tests/sdk_options.c" -L"$BUILD" -lkerncc -Wl,-rpath,"$BUILD" \
    -o "$BUILD/sdk-options-test"
"$CXX" -std=c++20 -Wall -Wextra -Werror -I"$HERE/include" \
    -I"$ROOT/cornerstone/Amalgam8/KernIR/include" \
    -I"${JSON_INCLUDE:-"$ROOT/third_party/openaipp/third_party/nlohmann-json/single_include"}" \
    "$HERE/tests/sdk_filters.cpp" -L"$BUILD" -lkerncc -Wl,-rpath,"$BUILD" \
    -o "$BUILD/sdk-filters-test"
"$BUILD/sdk-options-test"
"$BUILD/sdk-filters-test"
echo "KernCC SDK options and filters passed"
