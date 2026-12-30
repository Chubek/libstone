#!/usr/bin/env python3
"""Standalone real-tool interoperability and negative-path checks."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def run(*args, ok=True):
    p = subprocess.run([str(x) for x in args], capture_output=True, text=True)
    if (p.returncode == 0) != ok:
        raise AssertionError(f"{args}: exit {p.returncode}\n{p.stdout}\n{p.stderr}")
    return p


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kerncc", required=True, type=Path)
    parser.add_argument("--kernir", required=True, type=Path)
    parser.add_argument("--neotmg", required=True, type=Path)
    a = parser.parse_args()
    kcc, kir, neo = (p.resolve(strict=True) for p in (a.kerncc, a.kernir, a.neotmg))
    sample = Path(__file__).resolve().parents[2] / "examples/arithmetic.h"
    count = 0
    with tempfile.TemporaryDirectory(prefix="kerncc-integration-", dir=os.environ.get("TMPDIR")) as tmp:
        d = Path(tmp)
        j, b = d / "a.json", d / "a.bin"
        run(kcc, sample, "-o", j)
        run(kcc, "--binary", sample, "-o", b)
        raw = b.read_bytes()
        assert raw[:8] == b"KRNIR\x01\r\n" and raw[80:] == j.read_bytes()
        run(kir, "verify", j)
        run(kir, "verify", b)
        count += 3

        for label, blob in [
            ("truncated", raw[:-1]),
            ("extra", raw + b"x"),
            ("digest", raw[:16] + b"0" * 64 + raw[80:]),
            ("payload", raw[:-1] + bytes([raw[-1] ^ 1])),
        ]:
            path = d / label
            path.write_bytes(blob)
            run(kir, "verify", path, ok=False)
            count += 1

        archive = d / "liba.a"
        run(kir, "emit", j, "--target", "archive", "-o", archive, ok=False)
        assert not archive.exists()
        run(kir, "emit", b, "--target", "archive", "--trusted-native", "-o", archive)
        count += 2
        consumer = d / "consumer.c"
        consumer.write_text("extern int add(int,int);\n"
                            "int main(void){return add(-20,62)!=42;}\n")
        for cc in ("cc", "clang"):
            if not shutil.which(cc):
                print(f"SKIP {cc}: compiler unavailable")
                continue
            exe = d / ("consumer-" + cc)
            run(cc, "-std=c11", consumer, archive, "-o", exe)
            run(exe)
            count += 1

        shared = d / "a.so"
        run(kir, "emit", j, "--target", "shared", "--trusted-native",
            "--neotmg", neo, "-o", shared)
        inspected = run(kir, "inspect", shared)
        assert '"KrnIDL/1"' in inspected.stdout
        count += 1
        wasm = d / "a.wasm"
        run(kir, "emit", b, "--target", "wasm32", "-o", wasm)
        if shutil.which("node"):
            script = ("const fs=require('fs');"
                      "let e=new WebAssembly.Instance(new WebAssembly.Module("
                      "fs.readFileSync(process.argv[1]))).exports;"
                      "for(let a=-31;a<=31;a++)for(let b=-31;b<=31;b++)"
                      "if(e.add(a,b)!==a+b)process.exit(1);"
                      "for(let x=0;x<256;x++)if((e.sq(x)>>>0)!==x*x)process.exit(2);")
            run("node", "-e", script, wasm)
            count += 1
            print("Wasm independent execution: 3969 add and 256 sq calls")
        else:
            print("SKIP Wasm execution: node unavailable")
    print(f"PASS {count} integration checks")


if __name__ == "__main__":
    main()
