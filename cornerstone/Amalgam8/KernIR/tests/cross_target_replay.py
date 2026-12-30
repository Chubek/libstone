#!/usr/bin/env python3
"""Independent native replay: python3 cross_target_replay.py KERNCC KERNIR [CLANG].

Requires Linux, an LP64 signed-char frontend host and Clang's AArch64 backend.
This tests object replay and host execution, not AArch64 execution or portability
of arbitrary C ABIs. The source and its hashed physical dependency remain present.
"""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

if len(sys.argv) not in (3, 4):
    sys.exit(__doc__)
kcc, kir = (str(Path(x).resolve()) for x in sys.argv[1:3])
clang = shutil.which(sys.argv[3] if len(sys.argv) == 4 else "clang")
if not clang:
    sys.exit("Clang is required for this cross-target fixture")


def run(*args, cwd=None, ok=True):
    p = subprocess.run(list(map(str, args)), cwd=cwd, text=True, capture_output=True)
    if (p.returncode == 0) != ok:
        raise AssertionError((args, p.returncode, p.stdout, p.stderr))
    return p


def wrapper(path, *flags):
    # Executable wrappers are needed because --cc accepts one executable path.
    import shlex
    path.write_text("#!/bin/sh\nexec " +
                    " ".join(map(shlex.quote, (clang, *flags))) + ' "$@"\n')
    path.chmod(0o755)


with tempfile.TemporaryDirectory(prefix='kernir-cross-"') as tmp:
    d = Path(tmp)
    dep, src, ir = d / "dependency.h", d / 'input"file.c', d / "input.krnir"
    dep.write_text("#define CROSS_VALUE 7\nint cross_value(int);\n")
    src.write_text('#include "dependency.h"\n'
                   'int cross_value(int x) { return x + CROSS_VALUE + '
                   '__FILE__[sizeof(__FILE__) - 12]; }\n')
    run(kcc, "--analysis", "-I", d, src, "-o", ir)
    model = json.loads(ir.read_text())
    assert str(dep) in model["dependencies"]
    assert str(dep) in model["evidence"]["observed_dependency_sha256"]
    target = model["target"]
    assert (target["pointer_bits"], target["long_bits"], target["char_signed"]) == (64, 64, True), target
    run(kir, "verify", ir)

    cross = d / "aarch64-cc"
    unsigned = d / "aarch64-unsigned-cc"
    narrow = d / "i386-cc"
    wrapper(cross, "--target=aarch64-unknown-linux-gnu", "-ffreestanding", "-fsigned-char")
    wrapper(unsigned, "--target=aarch64-unknown-linux-gnu", "-ffreestanding", "-funsigned-char")
    wrapper(narrow, "--target=i386-unknown-linux-gnu", "-ffreestanding", "-fsigned-char")

    outputs = []
    for name in ("first", "second"):
        work = d / name
        work.mkdir()
        copy = work / "serialized.krnir"
        shutil.copyfile(ir, copy)
        obj = work / "cross.o"
        run(kir, "emit", copy, "--target", "object", "--trusted-native",
            "--cc", cross, "-o", obj, cwd=work)
        data = obj.read_bytes()
        assert data[:6] == b"\x7fELF\x02\x01" and int.from_bytes(data[18:20], "little") == 183
        assert b".kerncc-" not in data
        outputs.append(data)
    assert outputs[0] == outputs[1], "replay changed between isolated output directories"

    # ABI mismatches and untrusted input must fail before replacing an output.
    out = d / "sentinel.o"
    for compiler, diagnostic in ((unsigned, "char signedness mismatch"),
                                 (narrow, "width mismatch")):
        out.write_bytes(b"sentinel")
        p = run(kir, "emit", ir, "--target", "object", "--trusted-native",
                "--cc", compiler, "-o", out, ok=False)
        assert diagnostic in p.stderr, p.stderr
        assert out.read_bytes() == b"sentinel"
    p = run(kir, "emit", ir, "--target", "object", "--cc", cross, "-o", out, ok=False)
    assert "trusted" in p.stderr and out.read_bytes() == b"sentinel"

    # Execute a separately linked host artifact; this is not AArch64 execution.
    host = d / "host.o"
    run(kir, "emit", ir, "--target", "object", "--trusted-native", "-o", host)
    expected = os.fsencode(src)[-11] + 7
    driver = d / "driver.c"
    driver.write_text("extern int cross_value(int); int main(void) { "
                      f"for (int i=-50; i<=50; ++i) if (cross_value(i)!=i+{expected}) return 1; "
                      "return 0; }\n")
    exe = d / "host-test"
    run("cc", driver, host, "-o", exe)
    run(exe)

    dep.write_text("#define CROSS_VALUE 8\nint cross_value(int);\n")
    p = run(kir, "emit", ir, "--target", "object", "--trusted-native",
            "--cc", cross, "-o", out, ok=False)
    assert "observed dependency changed" in p.stderr and out.read_bytes() == b"sentinel"
    print("cross replay: 2 identical AArch64 ELF objects inspected offline; "
          "2 ABI mismatches, trust and changed dependency rejected; "
          "101 host calls passed; AArch64 execution not tested")
