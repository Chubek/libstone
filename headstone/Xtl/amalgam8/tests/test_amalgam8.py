#!/usr/bin/env python3
"""Standalone Amalgam8/Xtl header and generated-adapter checks."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
XTL = HERE.parents[1]
FIXTURES = HERE.parent / "fixtures"


def run(*args, **kwargs):
    subprocess.run([str(x) for x in args], check=True, **kwargs)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("amalgam8", type=Path, help="built Amalgam8 executable")
    args = parser.parse_args()
    tool = args.amalgam8.resolve()
    cc = os.environ.get("CC", "cc")
    cxx = os.environ.get("CXX", "c++")
    with tempfile.TemporaryDirectory(prefix="xtl-am8-") as tmp:
        root = Path(tmp)
        shutil.copy(FIXTURES / "XtlEval.am8", root)
        script = root / "XtlEval.am8"
        run(tool, "--api", script)
        generated = (root / "XtlEval.hpp").read_bytes()
        run(tool, "--api", script)
        assert (root / "XtlEval.hpp").read_bytes() == generated
        for compiler, standard, language in ((cc, "c11", "c"), (cxx, "c++11", "c++")):
            exe = root / ("eval-" + standard)
            run(compiler, "-x", language,
                "-std=" + standard, "-Wall", "-Wextra", "-Werror",
                "-I", root, "-I", XTL / "include",
                FIXTURES / "eval_consumer.c", "-o", exe)
            run(exe)

        # Bundle the real standalone Xtl public header.
        out = root / "xtl-amalgamated.h"
        command = [tool, "amalgamate", "-I", XTL / "include", "-o", out,
                   XTL / "include/xtl.h"]
        run(*command)
        first = out.read_bytes()
        run(*command)
        assert out.read_bytes() == first
        # No Xtl include directory. Compile only, as this fixture has no runtime.
        for compiler, standard, language in ((cc, "c11", "c"), (cxx, "c++11", "c++")):
            run(compiler, "-x", language,
                "-std=" + standard, "-Wall", "-Wextra", "-Werror",
                "-I", root, "-c", FIXTURES / "header_consumer.c",
                "-o", root / (standard + ".o"))
        # The compatibility tree currently has a guarded include cycle.
        # A failed publication must leave the previous result intact.
        failure = subprocess.run(
            [str(tool), "amalgamate", "-I", str(XTL / "include"), "-o",
             str(out), str(XTL / "include/tcl.h")], capture_output=True)
        assert failure.returncode == 1 and b"include cycle" in failure.stderr, failure.stderr
        assert out.read_bytes() == first
    print("Xtl Amalgam8 fixture checks passed")


if __name__ == "__main__":
    main()
