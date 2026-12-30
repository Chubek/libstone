#!/usr/bin/env python3
"""Exercise a typed CCAMR embedder with a trusted, inspected KernCC artifact."""
import argparse
import copy
import json
import os
from pathlib import Path
import subprocess
import tempfile


def run(*args):
    p = subprocess.run([str(x) for x in args], text=True, capture_output=True)
    if p.returncode:
        raise RuntimeError(f"{args}: exit {p.returncode}\n{p.stdout}\n{p.stderr}")
    return p.stdout


def check_interface(metadata):
    """Narrow fixture-specific signature gate, not general ABI validation."""
    functions = [f for f in metadata["functions"] if f["symbol"] == "add"]
    def is_int(t):
        return (t["spelling"] == "int" and not t["unsigned"] and
                t["pointers"] == 0 and not t["has_extent"])
    if metadata["format"] != "KrnIDL/1" or len(functions) != 1:
        raise ValueError("unexpected interface or symbol")
    f = functions[0]
    if (f["call_abi"] != "c-default" or f["variadic"] or f["local"] or
            not f["definition"] or not is_int(f["return_type"]) or
            len(f["parameters"]) != 2 or
            not all(is_int(p["type"]) for p in f["parameters"]) or
            metadata["target"]["int_bits"] != 32 or metadata["target"]["char_bits"] != 8):
        raise ValueError("incompatible add signature or target")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kerncc", required=True, type=Path)
    parser.add_argument("--kernir", required=True, type=Path)
    parser.add_argument("--neotmg", required=True, type=Path)
    parser.add_argument("--dynload", required=True, type=Path,
                        help="built libtdynload shared library")
    args = parser.parse_args()
    kcc, kir, neo = (p.resolve(strict=True) for p in (args.kerncc, args.kernir, args.neotmg))
    here = Path(__file__).resolve().parent
    root = here.parents[3]
    include = root / "headstone/CCAMR/include"
    if not (include / "ccamr/ccamr.hpp").is_file():
        raise RuntimeError("Headstone CCAMR headers unavailable; expand the checkout")
    with tempfile.TemporaryDirectory(prefix="kerncc-headstone-", dir=os.environ.get("TMPDIR")) as tmp:
        d = Path(tmp)
        ir, shared = d / "arithmetic.json", d / "arithmetic.so"
        run(kcc, root / "millstone/kerncc/examples/arithmetic.h", "-o", ir)
        run(kir, "verify", ir)
        run(kir, "emit", ir, "--target", "shared", "--trusted-native", "--neotmg", neo, "-o", shared)
        metadata = json.loads(run(kir, "inspect", shared))
        check_interface(metadata)
        # Negative metadata fixtures are never linked or called.
        for field in ("pointer", "variadic", "int_bits"):
            bad = copy.deepcopy(metadata)
            f = next(f for f in bad["functions"] if f["symbol"] == "add")
            if field == "pointer":
                f["parameters"][0]["type"]["pointers"] = 1
            elif field == "variadic":
                f["variadic"] = True
            else:
                bad["target"]["int_bits"] = 16
            try:
                check_interface(bad)
            except ValueError:
                pass
            else:
                raise AssertionError(f"accepted incompatible {field} fixture")
        dynload = args.dynload.resolve(strict=True)
        kerncc_lib = kir.parent / "libkerncc.so"
        # The adapter is not linked to the artifact: DynIDL inspects and opens it.
        run(os.environ.get("CXX", "c++"), "-std=c++20", "-O0", "-I", include,
            "-I", root / "tourchstone/dynidl/include",
            "-I", root / "tourchstone/dynload",
            "-I", root / "millstone/kerncc/include",
            "-I", root / "cornerstone/Amalgam8/KernIR/include",
            "-I", root / "third_party/openaipp/third_party/nlohmann-json/include",
            here / "headstone_adapter.cpp", dynload, kerncc_lib,
            "-Wl,-rpath," + str(dynload.parent),
            "-Wl,-rpath," + str(kerncc_lib.parent), "-o", d / "headstone")
        run(os.environ.get("CC", "cc"), "-std=c11", here / "headstone_oracle.c", "-o", d / "oracle")
        expected = run(d / "oracle")
        actual = run(d / "headstone", shared, "arithmetic")
        if actual != expected:
            raise AssertionError("CCAMR results differ from the independent C oracle")
        for name, source, mode in (
            ("extra", "int answer(void) { return 42; }\nint negate(int a) { return -a; }\n", "extra"),
            ("pointer", "int *identity(int *p) { return p; }\n", "reject"),
            ("three", "int triple(int a, int b, int c) { return a+b+c; }\n", "reject"),
            ("floating", "double half(double x) { return x/2; }\n", "reject"),
        ):
            header, item_ir, item_so = d / (name + ".h"), d / (name + ".json"), d / (name + ".so")
            header.write_text(source)
            run(kcc, header, "-o", item_ir)
            run(kir, "emit", item_ir, "--target", "shared", "--trusted-native", "--neotmg", neo, "-o", item_so)
            run(d / "headstone", item_so, mode)
        print("PASS 441 oracle add calls, unsigned unary, signed zero/unary, "
              "argument/trust/lifetime checks, ABI mismatch, and 3 real unsupported signatures; "
              "3 fixture metadata checks")


if __name__ == "__main__":
    main()
