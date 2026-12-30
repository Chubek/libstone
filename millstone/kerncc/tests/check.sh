#!/bin/sh
set -eu
KCC=$1
KIR=$2
SDK=$3
CABI=$4
MILLSTONE=$5
NEOTMG=$6
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT HUP INT TERM
"$KCC" --preset Ever-Lasting "$MILLSTONE/kerncc/examples/arithmetic.h" -o "$D/a.krnir"
"$KIR" verify "$D/a.krnir"
"$KIR" emit "$D/a.krnir" --target amir -o "$D/a.amir.json"
"$KIR" emit "$D/a.krnir" --target wasm32 -o "$D/a.wasm"
"$KIR" emit "$D/a.krnir" --target c11 -o "$D/a.c"
"$KIR" emit "$D/a.krnir" --target analysis -o "$D/analysis.json"
"$KIR" emit "$D/a.krnir" --target obligations -o "$D/obligations.json"
"$KIR" emit "$D/a.krnir" --target markdown -o "$D/doc.md"
"$KIR" emit "$D/a.krnir" --target object --trusted-native -o "$D/a.o"
"$KIR" emit "$D/a.krnir" --target archive --trusted-native -o "$D/a.a"
"$KIR" emit "$D/a.krnir" --target shared --trusted-native --neotmg "$NEOTMG" -o "$D/a.so"
"$KIR" inspect "$D/a.so" > "$D/a.idl.json"
"$NEOTMG" pipe "$D/a.idl.json" --pass krnidl-portable --pass idlgen:wit -o "$D/a.wit"
"$NEOTMG" pipe "$D/a.idl.json" --pass krnidl-portable --pass idlgen:proto3 -o "$D/a.proto"
grep -q 'add: func(a: s32, b: s32)' "$D/a.wit"
readelf -S "$D/a.so" | grep -q '\.interface'
"$SDK" "$MILLSTONE" "$D/a.so"
"$CABI"
# Native archive is usable without a KernCC runtime.
printf 'extern int add(int,int); int main(void){return add(19,23)!=42;}\n' > "$D/static.c"
cc -std=c11 "$D/static.c" "$D/a.a" -o "$D/static"
"$D/static"
# Independent WebAssembly runtime, if available.
if command -v node >/dev/null 2>&1; then
    node - "$D/a.wasm" <<'JS'
const fs=require("fs"),assert=require("assert");
const e=new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(process.argv[2]))).exports;
for(let a=-100;a<=100;a++)for(let b=-100;b<=100;b++)assert.equal(e.add(a,b),a+b);
for(let x=0;x<1000;x++)assert.equal(e.sq(x)>>>0,x*x);
console.log("Wasm: 41401 differential calls");
JS
else
    echo "SKIP: Node not available for Wasm execution"
fi
# Actual Millstone kernel: dependency-aware frontend, ABI metadata, native calls.
"$KCC" --preset Ever-Lasting --catalog "$MILLSTONE" -I "$(cc -print-file-name=include)" \
    -I "/usr/include/$(cc -dumpmachine)" -I /usr/include ring -o "$D/ring.krnir"
"$KIR" emit "$D/ring.krnir" --target shared --trusted-native --neotmg "$NEOTMG" -o "$D/ring.so"
"$KIR" inspect "$D/ring.so" > "$D/ring.idl.json"
python3 - "$D/ring.so" "$D/ring.idl.json" <<'PY'
import ctypes as C,json,sys
data=json.load(open(sys.argv[2]))
assert len(data['functions'])==4 and len(data['portable_excluded'])==4
class Ring(C.Structure):
    _fields_=[('data',C.c_void_p),('head',C.c_size_t),('length',C.c_size_t),
              ('capacity',C.c_size_t),('stride',C.c_size_t)]
lib=C.CDLL(sys.argv[1])
lib.mulib_ring_init.argtypes=[C.POINTER(Ring),C.c_size_t,C.c_size_t]
lib.mulib_ring_init.restype=C.c_int
for name in ['write','read']:
    fn=getattr(lib,'mulib_ring_'+name)
    fn.argtypes=[C.POINTER(Ring),C.c_void_p];fn.restype=C.c_int
lib.mulib_ring_free.argtypes=[C.POINTER(Ring)];lib.mulib_ring_free.restype=None
r=Ring()
assert lib.mulib_ring_init(C.byref(r),4,C.sizeof(C.c_int))
for i in range(4): assert lib.mulib_ring_write(C.byref(r),C.byref(C.c_int(i)))
assert not lib.mulib_ring_write(C.byref(r),C.byref(C.c_int(99)))
for i in range(4):
    result=C.c_int()
    assert lib.mulib_ring_read(C.byref(r),C.byref(result)) and result.value==i
assert not lib.mulib_ring_read(C.byref(r),None)
lib.mulib_ring_free(C.byref(r)); assert r.length==0 and not r.data
print("Millstone ring: allocation, FIFO, full/empty, free passed")
PY
# Invalid metadata and failed outputs must not silently pass.
printf bad > "$D/bad.bin"
objcopy --update-section ".interface=$D/bad.bin" "$D/a.so" "$D/bad.so"
if "$KIR" inspect "$D/bad.so"; then echo "accepted corrupt section" >&2; exit 1; fi
if "$KIR" emit "$D/a.krnir" --target shared --trusted-native --cc /bin/false --neotmg "$NEOTMG" -o "$D/a.so"; then
    echo "accepted failed compiler" >&2; exit 1
fi
"$KIR" inspect "$D/a.so" >/dev/null
if "$KIR" emit "$D/ring.krnir" --target amir -o "$D/no.amir"; then
    echo "accepted unsupported pointer-heavy semantic transpilation" >&2; exit 1
fi
python3 "$MILLSTONE/kerncc/tests/frontend_includes.py" "$KCC" "$KIR"
echo "KernCC end-to-end checks passed"
