#!/usr/bin/env python3
"""Independent CBOR/MessagePack/JSON cross-format oracle.
Optional: python3 -m pip install cbor2 msgpack; run from any directory.
"""
import ctypes
import json
import os
from pathlib import Path
import random
import subprocess
import tempfile

import cbor2
import msgpack

SOURCE = r"""
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_UTF8
#include "mulib-exchange-binary.h"
#include "mulib-exchange-json.h"
int transcode(int from,int to,const unsigned char *p,size_t n,
              unsigned char *dst,size_t cap,size_t *written,unsigned *loss)
{
    mulib_ex_node nodes[2048];
    unsigned char data[65536],scratch[65536];
    mulib_ex_arena a={nodes,2048,0,data,sizeof data,0};
    mulib_ex_options o=mulib_ex_default_options();
    const mulib_ex_codec *codecs[]={mulib_ex_json_codec(),mulib_ex_cbor_codec(),mulib_ex_msgpack_codec()};
    if(from<0||from>2||to<0||to>2)return -1;
    o.allowed_loss=MULIB_EX_LOSS_TYPE;
    return mulib_ex_transcode(codecs[from],codecs[to],p,n,&o,&o,&a,scratch,sizeof scratch,dst,cap,written,loss);
}
"""

def random_value(rng, level=0):
    options = [
        None, True, False, rng.randint(-(2**63), 2**64 - 1),
        rng.choice(["", "a\0b", "雪", "😀", "ط", '"\\\r\n', "plain"]),
    ]
    if level < 3:
        options += [
            [random_value(rng, level + 1) for _ in range(rng.randrange(5))],
            {f"k{i}雪": random_value(rng, level + 1) for i in range(rng.randrange(5))}
        ]
    return rng.choice(options)

def main():
    kernels = Path(__file__).resolve().parents[1] / "kernels"
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / "probe.c").write_text(SOURCE)
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-O2",
                        "-Wall", "-Wextra", "-Wpedantic", "-Werror",
                        "-shared", "-fPIC", "-I", str(kernels), str(d/"probe.c"),
                        "-o", str(d/"probe.so")], check=True)
        fn = ctypes.CDLL(str(d/"probe.so")).transcode
        fn.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_size_t,
                       ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t),
                       ctypes.POINTER(ctypes.c_uint)]
        fn.restype = ctypes.c_int
        enc = [lambda x: json.dumps(x, ensure_ascii=False).encode(), cbor2.dumps,
               lambda x: msgpack.packb(x, use_bin_type=True)]
        dec = [json.loads, cbor2.loads, lambda x: msgpack.unpackb(x, raw=False)]
        rng = random.Random(42831)
        count = 0
        for value in [-(2**63), 2**64-1, {}, [], None, "", "a\0b"] + [random_value(rng) for _ in range(1000)]:
            for src in range(3):
                payload = enc[src](value)
                for target in range(3):
                    dst = ctypes.create_string_buffer(65536)
                    n, loss = ctypes.c_size_t(), ctypes.c_uint()
                    status = fn(src, target, payload, len(payload), dst, len(dst), ctypes.byref(n), ctypes.byref(loss))
                    assert status == 0, (src, target, value, status)
                    assert dec[target](dst.raw[:n.value]) == value, (src, target, value)
                    assert loss.value in (0, 1)
                    count += 1
        print(f"{count} independent cross-format comparisons passed")

if __name__ == "__main__":
    main()
