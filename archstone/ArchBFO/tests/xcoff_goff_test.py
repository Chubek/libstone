#!/usr/bin/env python3
"""Exercise real LLVM-produced XCOFF/GOFF objects and malformed variants.

Run from ArchBFO: python3 tests/xcoff_goff_test.py /path/to/archbfo
Requires clang with AIX and z/OS targets and llvm-readobj.
"""
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


cli = str(Path(sys.argv[1]).resolve())
env = dict(os.environ, ARCHBFO_FORMAT_PATH=str(Path("formats").resolve()))

if not shutil.which("clang") or not shutil.which("llvm-readobj"):
    print("Skipping LLVM XCOFF/GOFF checks: clang or llvm-readobj unavailable")
    sys.exit(0)
for target in ("powerpc-ibm-aix", "powerpc64-ibm-aix", "s390x-ibm-zos"):
    probe = subprocess.run(["clang", "-target", target, "-x", "c", "-c",
                            "-o", os.devnull, "-"], input="int x;",
                           text=True, capture_output=True)
    if probe.returncode:
        print(f"Skipping LLVM XCOFF/GOFF checks: clang target {target} unavailable")
        sys.exit(0)


def run(*args, **kwargs):
    return subprocess.run(args, check=True, text=True, capture_output=True, **kwargs)


def inspect(path):
    return run(cli, "inspect", str(path), env=env).stdout


tmp_root = "/tmp/opencode" if Path("/tmp/opencode").is_dir() else None
with tempfile.TemporaryDirectory(dir=tmp_root) as tmp:
    tmp = Path(tmp)
    for bits, target in ((32, "powerpc-ibm-aix"), (64, "powerpc64-ibm-aix")):
        obj = tmp / f"xcoff{bits}.o"
        run("clang", "-target", target, "-x", "c", "-c", "-o", str(obj), "-",
            input="extern int bar(int); int foo(int x) { return bar(x); }")
        oracle = run("llvm-readobj", "--sections", "--symbols", "--relocations", str(obj)).stdout
        text = inspect(obj)
        assert f"xcoff{bits} {bits}-bit big endian" in text
        assert "Name: .text" in oracle and "name=.text" in text
        assert "Name: .bar" in oracle and "name=.bar" in text
        assert "R_RBR .bar(3) 0x99" in oracle
        assert re.search(r"relocations\[0\].*bit_width=0x1a .*raw_size=0x99 .*signed=0x1", text)
        assert f"bit_width=0x{bits:x}" in text
        assert "aux_count=0x2" in text
        data = bytearray(obj.read_bytes())
        symoff = int.from_bytes(data[8:12 if bits == 32 else 16], "big")
        data[symoff + 17] = 255
        bad = tmp / f"xcoff{bits}-bad-aux.o"
        bad.write_bytes(data)
        assert subprocess.run([cli, "inspect", str(bad)], env=env, capture_output=True).returncode != 0
        run(cli, "compile", f"formats/xcoff{bits}.abfo",
            "-o", str(tmp / f"xcoff{bits}.bfoir"), env=env)

    obj = tmp / "goff.o"
    run("clang", "-target", "s390x-ibm-zos", "-x", "c", "-c", "-o", str(obj), "-",
        input="int foo(int x) { return x+1; }")
    data = obj.read_bytes()
    assert len(data) >= 160 and len(data) % 80 == 0
    text = inspect(obj)
    for i in range(len(data) // 80):
        card = data[i * 80:(i + 1) * 80]
        assert card[0] == 3 and card[2] == 0
        line = next(line for line in text.splitlines() if line.startswith(f"records[{i}] "))
        for expected in (f"flags=0x{card[1] & 15:x}", f"type=0x{card[1] >> 4:x}",
                         f"record_offset=0x{i * 80:x}", f"offset=0x{i * 80 + 3:x}"):
            assert expected in line
    bad = tmp / "goff-bad-card.o"
    broken = bytearray(data)
    broken[80] = 0
    bad.write_bytes(broken)
    assert subprocess.run([cli, "inspect", str(bad)], env=env, capture_output=True).returncode != 0
    run(cli, "compile", "formats/goff.abfo", "-o", str(tmp / "goff.bfoir"), env=env)

print("LLVM XCOFF and GOFF descriptor checks passed")
