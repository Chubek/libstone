#!/bin/sh
set -eu
build=$1
cc=$2
cxx=$3
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
python3 tests/fixtures.py "$tmp/fixtures"
cat > "$tmp/sample.c" <<'C'
extern int external(int);
int sample(int x) { return external(x)+3; }
C
"$cc" -c "$tmp/sample.c" -o "$tmp/sample.o"
"$build/test" "$tmp/fixtures" "$tmp/sample.o"
"$build/abi-test"
export ARCHBFO_FORMAT_PATH="$PWD/formats"
python3 tests/tls.py "$build/archbfo" "$cc"
python3 tests/test_te_uf2.py "$build/archbfo"
python3 tests/dex_jvm.py "$build/archbfo"
python3 tests/aout_ecoff.py "$build/archbfo"
python3 tests/tar_gzip.py "$build/archbfo"
python3 tests/xcoff_goff_test.py "$build/archbfo"
"$cxx" -std=c++20 -Wall -Wextra -Iinclude tests/omf_ihex_srec.cpp -o "$tmp/omf-ihex-srec"
"$tmp/omf-ihex-srec"
"$build/archbfo" sections "$tmp/sample.o" | grep 'name=.text'
"$build/archbfo" symbols "$tmp/sample.o" | grep 'name=sample'
"$build/archbfo" relocations "$tmp/sample.o" | grep 'symbol='
"$build/archbfo" convert "$tmp/sample.o" --format elf64le -o "$tmp/copy.o"
cmp "$tmp/sample.o" "$tmp/copy.o"
"$build/archbfo" extract "$tmp/sample.o" .text -o "$tmp/text"
objcopy -O binary --only-section=.text "$tmp/sample.o" "$tmp/text.expected"
cmp "$tmp/text" "$tmp/text.expected"
printf '\000.text\000.shstrtab\000' > "$tmp/names"
"$build/archbfo" build elf64le relocatable_text --param machine=62 --blob names="$tmp/names" --blob text="$tmp/text" -o "$tmp/built.o"
readelf -h "$tmp/built.o" | grep 'REL (Relocatable file)'
readelf -S "$tmp/built.o" | grep '\.text'
ld -r "$tmp/built.o" -o "$tmp/link.o"
ar rcs "$tmp/real.a" "$tmp/sample.o"
"$build/archbfo" inspect "$tmp/real.a" | grep 'sample.o'
"$build/archbfo" compile formats/elf64le.abfo -o "$tmp/elf.bfoir"
"$build/archbfo" compile "$tmp/elf.bfoir" --native -o "$tmp/elf.hpp"
cat > "$tmp/native.cpp" <<'CPP'
#include "elf.hpp"
#include <archbfo/archbfo.hpp>
int main(int argc,char** argv) {
    if(argc!=3)return 1;
    auto d=archbfo_generated::descriptor();
    if(archbfo::encode_bfoir(d)!=archbfo::load_file(argv[1]))return 2;
    auto o=archbfo::decode(d,archbfo::load_file(argv[2]));return o.select(archbfo::Role::section).size()<3;
}
CPP
"$cxx" -std=c++20 -Wall -Wextra -Werror -Iinclude "$tmp/native.cpp" -o "$tmp/native"
"$tmp/native" "$tmp/elf.bfoir" "$tmp/sample.o"
echo "CLI, ELF writer/linker, archive, generated C++ and C ABI checks passed"
cat > "$tmp/interface.c" <<'C'
__attribute__((section(".interface"),used))
static const char data[15]="hello-interface";
int visible(void) { return data[0]; }
C
"$cc" -shared -fPIC "$tmp/interface.c" -o "$tmp/interface.so"
"$cxx" -std=c++20 -Wall -Wextra -Werror -Iinclude -I../../tourchstone/dynload tests/dynload.cpp -o "$tmp/dynload"
"$tmp/dynload" formats "$tmp/interface.so"
printf keep > "$tmp/preserved"
if "$build/archbfo" convert "$tmp/sample.o" --format elf32le -o "$tmp/preserved"; then exit 1; fi
test "$(cat "$tmp/preserved")" = keep
