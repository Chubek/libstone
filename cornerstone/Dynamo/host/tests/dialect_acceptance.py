#!/usr/bin/env python3
"""Compile and run the standalone C11 consumer emitted by the dialect gate."""

import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    executable, compiler, scratch = sys.argv[1:]
    fixtures = Path(__file__).resolve().with_name("dialect")
    with tempfile.TemporaryDirectory(prefix="skein-", dir=scratch) as output:
        subprocess.run([executable, fixtures, output], check=True)
        for representation in ("linear", "tree", "graph", "stack", "register", "wave", "custom"):
            directory = Path(output) / representation
            binary = directory / "consumer"
            print(f"Generated scalar consumer for {representation} declarations", flush=True)
            subprocess.run(
                [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                 "-I", directory, fixtures / "consumer.c", "-o", binary],
                check=True,
            )
            subprocess.run([binary], check=True)
        directory = Path(output) / "graph"
        invalid = directory / "bad-operand.c"
        invalid.write_text(
            '#include "skein-generated.h"\n'
            '#include "skein-aliases.h"\n'
            "int bad(program *p, word a, boolean b, word *r) {\n"
            "    return build_braid(p, a, b, r);\n"
            "}\n",
            encoding="utf-8",
        )
        refused = subprocess.run(
            [compiler, "-std=c11", "-fsyntax-only", invalid],
            capture_output=True,
            text=True,
        )
        if refused.returncode == 0 or "build_braid" not in refused.stderr:
            raise RuntimeError(f"C11 compiler did not refuse the typed operand: {refused.stderr}")
        print("PASS C11 rejects a bool handle at an int:8 builder parameter")


if __name__ == "__main__":
    main()
