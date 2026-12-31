#!/bin/sh
# Args: compiled integer.cpp test binary, NeoTMG executable, optional C compiler.
set -eu
bin=$1
neo=$2
cc=${3:-cc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# C signatures and target facts are determined from a real host C compiler.
cat >"$tmp/facts.c" <<'C'
#include <limits.h>
#include <stdio.h>
int main(void) {
    printf("%d %zu %zu %zu %zu %zu %d %zu %zu %zu %zu\n", CHAR_BIT, sizeof(short)*CHAR_BIT, sizeof(int)*CHAR_BIT,
        sizeof(long)*CHAR_BIT, sizeof(long long)*CHAR_BIT, sizeof(void*)*CHAR_BIT, CHAR_MIN < 0,
        _Alignof(int), _Alignof(void*), _Alignof(float), _Alignof(double));
}
C
"$cc" -std=c11 "$tmp/facts.c" -o "$tmp/facts"
"$tmp/facts" > "$tmp/facts.txt"
python3 - "$tmp" <<'PY'
import json, pathlib, sys
p=pathlib.Path(sys.argv[1])
keys='char_bits short_bits int_bits long_bits long_long_bits pointer_bits char_signed int_alignment pointer_alignment float_alignment double_alignment'.split()
target=dict(zip(keys,map(int,(p/'facts.txt').read_text().split())))
target['char_signed']=bool(target['char_signed'])
def t(s,ptr=0): return dict(spelling=s,pointers=ptr,unsigned=s.startswith('unsigned'),readonly=False,has_extent=False,extent=0)
def f(name,r,args):
    return dict(name=name,symbol=name,definition=True,variadic=False,call_abi='c-default',
        return_type=r,parameters=[dict(name='a'+str(i),type=a,declaration=a['spelling']+(' *' if a['pointers'] else '')+' a'+str(i)) for i,a in enumerate(args)])
functions=[f('narrow',t('signed char'),[t('signed char')]),f('small',t('unsigned short'),[t('unsigned short')]),
    f('mixed',t('long long'),[t(s) for s in ['int','unsigned int','short','unsigned char','long','unsigned long','long long','unsigned long long']]),
    f('identity',t('long long'),[t('long long')]),f('boolean',t('int'),[t('bool')]),f('huge',t('unsigned long long'),[]),
    f('reset',t('void'),[]),f('pointer',t('int',1),[t('int',1)])]
(p/'input.json').write_text(json.dumps(dict(format='KrnIDL-input/1',kernel='fixture',target=target,functions=functions,types=[],dependencies=[],prepared_sha256='0'*64,contracts='unknown')))
PY
"$neo" pipe "$tmp/input.json" --pass krnidl -o "$tmp/interface.json"
cat >"$tmp/fixture.c" <<'C'
signed char narrow(signed char x) { return x; }
unsigned short small(unsigned short x) { return x; }
long long mixed(int a,unsigned int b,short c,unsigned char d,long e,unsigned long f,long long g,unsigned long long h) {
    return (long long)a + b + c + d + e + (long long)f + g + (long long)h;
}
long long identity(long long x) { return x; }
int boolean(_Bool x) { return x ? 1 : 0; }
unsigned long long huge(void) { return 9223372036854775808ULL; }
void reset(void) {}
int* pointer(int* p) { return p; }
C
python3 - "$tmp" <<'PY'
import pathlib,sys
p=pathlib.Path(sys.argv[1]); data=(p/'interface.json').read_bytes()
blob=b'KRNIDL1\0'+len(data).to_bytes(8,'little')+data
with (p/'fixture.c').open('a') as f:
    f.write('\n__attribute__((used,section(".interface"),aligned(1))) static const unsigned char interface_data[] = {'+','.join(map(str,blob))+'};\n')
PY
"$cc" -std=c11 -shared -fPIC "$tmp/fixture.c" -o "$tmp/fixture.so"
"$bin" "$tmp/fixture.so"
