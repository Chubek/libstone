#!/usr/bin/env python3
"""Assemble, validate, link, lift again, and run a generated SysV function."""

import pathlib
import platform
import subprocess
import sys
import tempfile


def main():
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        return 77
    test, profile, compiler, scratch = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="native-x86-64-", dir=scratch) as root:
        root = pathlib.Path(root)
        assembly = root / "generated.s"
        obj = root / "generated.o"
        harness = root / "harness.c"
        exe = root / "linked"
        with assembly.open("wb") as stream:
            subprocess.run([test, profile, "emit"], stdout=stream, check=True)
        harness.write_text(
            "#include <stdint.h>\nextern int64_t dynamo_entry(void);\n"
            "int main(void) { return dynamo_entry() != INT64_C(74); }\n",
            encoding="ascii",
        )
        subprocess.run([compiler, "-c", assembly, "-o", obj], check=True)
        subprocess.run([test, profile, "inspect", obj], check=True)
        subprocess.run([compiler, "-no-pie", harness, obj, "-o", exe], check=True)
        subprocess.run([test, profile, "inspect", exe], check=True)
        subprocess.run([exe], check=True, timeout=5)
        print("ELF object and executable lift to the original branches, loop and call; linked result = 74")
    return 0


if __name__ == "__main__":
    sys.exit(main())
