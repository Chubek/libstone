#!/usr/bin/env python3
"""Replay ProofGen products and consume them with the actual companion tools."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run(*args, text=None, success=True):
    p = subprocess.run([str(x) for x in args], input=text, capture_output=True,
                       text=True, timeout=60)
    if (p.returncode == 0) != success:
        raise AssertionError((args, p.returncode, p.stdout, p.stderr))
    return p


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("proofgen", "fixtures", "shiba-front", "asdlc", "neotmg", "amalgam8", "xbind", "cc", "cxx", "rustc"):
        parser.add_argument("--"+arg, required=True, type=Path)
    a = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="proofgen-interop-") as directory:
        root = Path(directory)
        language = root/"language"
        run(a.proofgen, "language", a.fixtures/"calculator.hen", "--target", "python", "--out", language)
        run(a.proofgen, "replay", language/"proofgen.hppg")
        frontend = language/"frontend"
        grammar = frontend/"grammar.nt"
        schema = frontend/"Calculator.asdl"
        shiba = [a.shiba_front, "--manifest", frontend/"profile.yaml", "--require-checked", "--semantic-status"]
        translate = [a.neotmg, "translate", grammar, "--full", "--steps", "10000"]
        run(a.asdlc, "--check", schema)
        generated = run(a.asdlc, "--no-line-directives", schema).stdout
        assert "C_Combine" in generated and "f_weight" in generated
        assert not json.loads(run(a.neotmg, "grammar-check", grammar).stdout)["diagnostics"]
        for source, value in [("Literal(-20)", -20), ("Combine(Literal(-3), -10, Literal(12))", 42),
                              ("Combine(Literal(1),2,Combine(Literal(3),4,Literal(5)))", 19)]:
            assert "semantic-status: checked" in run(*shiba, text=source).stderr
            # CCLog's NeoTMG token rules expect canonical scalar lexemes
            # adjacent to their delimiters; pass the actual DSLGen product.
            canonical = run(sys.executable, frontend/"run.py", "--canonical", text=source).stdout.strip()
            assert run(*translate, text=canonical).stdout.strip() == canonical
            assert json.loads(run(sys.executable, frontend/"run.py", text=source).stdout) == value
            assert int(run(a.proofgen, "run", language/"proofgen.hppg", canonical).stdout) == value
        bad = "Combine(Literal(0),Literal(1),Literal(2))"
        run(*translate, text=bad, success=False)
        run(*shiba, text=bad, success=False)
        run(sys.executable, frontend/"run.py", text=bad, success=False)

        binding = root/"binding"
        run(a.proofgen, "compile", a.fixtures/"twice.hpir", "--target", "c-bv64-interop", "--out", binding)
        run(a.proofgen, "replay", binding/"proofgen.hppg")
        # Generate wrapper/binding files outside the replayed artifact directory.
        original = binding/"target"
        wrapper = root/"ProofGenBridge.am8"
        wrapper.write_bytes((original/wrapper.name).read_bytes())
        run(a.amalgam8, wrapper)
        probe = root/"probe.c"
        probe.write_text(
            '#include "proofgen_entry.h"\n#include "ProofGenBridge.hpp"\n'
            'int main(void) { return proofgen_forward(UINT64_MAX) != UINT64_MAX - 1; }\n')
        object_file = root/"program.o"
        run(a.cc, "-std=c11", "-Werror", "-c", original/"program.c", "-o", object_file)
        run(a.cc, "-std=c11", "-Werror", "-I", original, probe, object_file, "-o", root/"probe")
        run(root/"probe")
        signature = root/"signature.cpp"
        signature.write_text(run(a.xbind, "--emit-check", "proofgen", original).stdout)
        run(a.cxx, "-std=c++20", "-Werror", "-I", original, "-fsyntax-only", signature)
        rust = run(a.xbind, "--emit-rust", "proofgen", original).stdout
        assert "fn proofgen_entry(a0: u64) -> u64" in rust, rust
        crate = root/"proofgen_sys.rs"
        crate.write_text(rust)
        library = root/"libproofgen_sys.rlib"
        run(a.rustc, "--edition=2024", "--crate-type=rlib", crate, "-o", library)
        caller = root/"caller.rs"
        caller.write_text(
            "fn main() {\n"
            "    let mut x = u64::MAX;\n"
            "    for _ in 0..1024 {\n"
            "        assert_eq!(unsafe { proofgen_sys::proofgen_entry(x) }, x.wrapping_mul(2));\n"
            "        x = x.wrapping_mul(6364136223846793005).wrapping_add(1);\n"
            "    }\n"
            "}\n")
        run(a.rustc, "--edition=2024", "--extern", f"proofgen_sys={library}",
            "-C", f"link-arg={object_file}", caller, "-o", root/"caller")
        run(root/"caller")
        run(a.proofgen, "replay", binding/"proofgen.hppg")
    print("ProofGen products replayed and consumed by Shiba30, native ASDL, NeoTMG, DSLGen, Amalgam8 and Tourchstone XBind")


if __name__ == "__main__":
    main()
