#!/usr/bin/env python3
"""Independent codec interoperability; optional Python packages:
cbor2, msgpack, pymongo, py-ubjson, amazon.ion, flatbuffers.
Neither these packages nor a C compiler are loaded by the kernel itself.
Run: python3 millstone/tests/check-binary-exchange-interop.py
"""
import ctypes
import os
from pathlib import Path
import random
import subprocess
import tempfile

import cbor2
import msgpack
import bson
import ubjson
import amazon.ion.simpleion as ion
from flatbuffers import flexbuffers

BRIDGE = r"""
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#include "mulib-cbor-native.h"
#include "mulib-messagepack-native.h"
#include "mulib-bson-native.h"
#include "mulib-ubjson.h"
#include "mulib-ion-binary.h"
#include "mulib-flexbuffers.h"
int cbor(const void *p,size_t n){return mulib_cbor_native_validate(p,n);}
int mp(const void *p,size_t n){return mulib_messagepack_native_validate(p,n);}
int bson(const void *p,size_t n){mulib_bin_slice s;return mulib_bson_native_document(p,n,&s);}
int ubj(const void *p,size_t n){return mulib_ubjson_validate(p,n);}
int ion(const void *p,size_t n){return mulib_ion_binary_validate(p,n);}
int flex(const void *p,size_t n){return mulib_flexbuffers_validate(p,n);}
size_t fixture(unsigned id,unsigned char *out,size_t cap){
    mulib_buffer_t b={NULL,0,0},tmp={NULL,0,0}; int ok=0;
    switch(id){
    case 0:
      ok=mulib_cbor_native_put_head(&b,4,2)&&mulib_cbor_native_put_head(&b,0,UINT64_MAX)
        &&mulib_cbor_native_put_string(&b,0,"\000x",2); break;
    case 1:
      ok=mulib_messagepack_native_put_container(&b,0,2)&&mulib_messagepack_native_put_int(&b,INT64_MIN)
        &&mulib_messagepack_native_put_payload(&b,MULIB_BIN_EXT,42,"x",1); break;
    case 2:
      ok=mulib_bson_native_put_binary(&tmp,"x",1,0,"\000x",2)
        &&mulib_bson_native_put_document(&b,tmp.data,tmp.length); break;
    case 3:
      ok=mulib_ubjson_put_container(&b,0,'U',2,"\001\177",2); break;
    case 4:
      ok=mulib_ion_binary_put_version(&b)&&mulib_ion_binary_put_int(&b,INT64_MIN); break;
    case 5: {
      uint64_t v[]={1,256,UINT64_MAX};
      ok=mulib_flexbuffers_put_uint_vector(&b,v,3); break;
    }}
    size_t n=ok&&b.length<=cap?b.length:0;
    if(n)memcpy(out,b.data,n);
    mulib_buffer_free(&b);mulib_buffer_free(&tmp);return n;
}
"""


def run(library):
    r = random.Random(2345087)

    def value(depth):
        k = r.randrange(9 if depth else 7)
        if k == 0:
            return None
        if k == 1:
            return bool(r.randint(0, 1))
        if k == 2:
            return r.randint(-(1 << 63), (1 << 63) - 1)
        if k == 3:
            return r.random() * 1e20
        if k == 4:
            return "".join(r.choice("abc XYZéژ山😀") for _ in range(r.randrange(20)))
        if k == 5:
            return r.randint(-255, 255)
        if k == 6:
            return ""
        if k == 7:
            return [value(depth - 1) for _ in range(r.randrange(6))]
        return {f"k{i}": value(depth - 1) for i in range(r.randrange(6))}

    values = [value(3) for _ in range(1000)]
    encoders = {
        "cbor": cbor2.dumps,
        "mp": lambda o: msgpack.packb(o, use_bin_type=True),
        "bson": lambda o: bson.encode({"root": o}),
        "ubj": ubjson.dumpb,
        "ion": lambda o: ion.dumps(o, binary=True),
        "flex": flexbuffers.Dumps,
    }
    for name, encode in encoders.items():
        valid = getattr(library, name)
        valid.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        valid.restype = ctypes.c_int
        for obj in values:
            data = bytes(encode(obj))
            assert valid(data, len(data)), (name, obj, data.hex())

    fixture = library.fixture
    fixture.argtypes = [ctypes.c_uint, ctypes.c_void_p, ctypes.c_size_t]
    fixture.restype = ctypes.c_size_t
    out = ctypes.create_string_buffer(1024)
    decoders = [
        (cbor2.loads, [(1 << 64) - 1, b"\0x"]),
        (lambda p: msgpack.unpackb(p, raw=False), [-(1 << 63), msgpack.ExtType(42, b"x")]),
        (bson.decode, {"x": b"\0x"}),
        (ubjson.loadb, b"\x01\x7f"),  # typed U array may project as bytes
        (ion.loads, -(1 << 63)),
        (flexbuffers.Loads, [1, 256, (1 << 64) - 1]),
    ]
    for idx, (decode, expected) in enumerate(decoders):
        n = fixture(idx, out, len(out))
        assert n
        actual = decode(out.raw[:n])
        if idx == 3 and isinstance(actual, list):
            actual = bytes(actual)
        assert actual == expected, (idx, actual, expected)
    print("6000 independently encoded messages accepted, 6 native writer payloads decoded")


def main():
    kernels = Path(__file__).resolve().parents[1] / "kernels"
    with tempfile.TemporaryDirectory() as d:
        src = Path(d) / "bridge.c"
        so = Path(d) / "bridge.so"
        src.write_text(BRIDGE)
        subprocess.check_call(
            [os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra",
             "-Wpedantic", "-Werror", "-shared", "-fPIC", "-I", str(kernels),
             str(src), "-o", str(so)]
        )
        run(ctypes.CDLL(str(so)))


if __name__ == "__main__":
    main()
