#!/usr/bin/env python3
"""Assemble the actual MLVM-emitted code and link with an independent C compiler."""
from pathlib import Path
import subprocess
import sys
import tempfile

emitter, compiler, oracle = sys.argv[1:]
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    asm = root / "wrappers.s"
    asm.write_bytes(subprocess.check_output([emitter], timeout=30))
    executable = root / "oracle"
    subprocess.run([compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    oracle, str(asm), "-o", str(executable)], check=True, timeout=30)
    subprocess.run([str(executable)], check=True, timeout=30)
