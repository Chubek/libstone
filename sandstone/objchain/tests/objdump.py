#!/usr/bin/env python3
"""Standalone smoke tests: python3 objdump.py /path/to/objchain-objdump."""
import os
import pty
import re
import select
import subprocess
import sys
import tempfile
import time
from pathlib import Path

tool = os.path.abspath(sys.argv[1])
with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    source = root / "input.s"
    obj = root / "input.o"
    source.write_text(".text\n.globl entry\nentry:\n call external\n ret\n"
                      ".globl _Z3foov\n_Z3foov:\n nop\n ret\n"
                      ".section .data\n.byte 0x90\n")
    subprocess.run([sys.argv[2] if len(sys.argv) > 2 else "cc",
                    "-c", str(source), "-o", str(obj)], check=True)

    def run(*args, **kwargs):
        return subprocess.run([tool, *map(str, args)], capture_output=True, **kwargs)

    result = run("--plain", obj)
    assert result.returncode == 0, result.stderr
    assert b"entry" in result.stdout and b"call" in result.stdout
    assert b"R_X86_64_PLT32" in result.stdout and b"external" in result.stdout
    assert b".data" not in result.stdout
    assert b"\x1b" not in result.stdout
    result = run("--plain", "--intel", obj)
    assert result.returncode == 0 and b"call" in result.stdout
    assert b"ret" in result.stdout
    result = run("--plain", "--demangle", "--no-bytes", obj)
    assert result.returncode == 0 and b"foo()" in result.stdout
    assert b"_Z3foov" not in result.stdout
    assert re.search(rb"(?m)^[ \t]*[0-9a-f]+:[ \t]+nop[ \t]*$", result.stdout)
    result = run("--plain", "--all", "--section", ".data", obj)
    assert result.returncode == 0 and b".data" in result.stdout
    assert b"nop" in result.stdout
    assert run("--section", ".missing", obj).returncode != 0
    assert run(source).returncode != 0
    assert run("--section").returncode == 2
    assert run("--help").returncode == 0
    # A filename starting with a dash is never interpreted by the backend.
    odd = root / "-odd.o"
    odd.write_bytes(obj.read_bytes())
    assert run("--plain", "--", "-odd.o", cwd=root).returncode == 0
    # A missing decoder is reported, not silently treated as a successful dump.
    assert run(obj, env={**os.environ, "PATH": ""}).returncode != 0

    # Neither validation nor backend diagnostics may emit terminal escapes.
    bad = root / "bad\x1b[31m.o"
    bad.write_text("not an object")
    result = run(bad)
    assert result.returncode != 0 and b"\x1b" not in result.stderr
    result = run("--section", ".missing\x1b[31m", obj)
    assert result.returncode != 0 and b"\x1b" not in result.stderr

    # Exercise both pipes at once: a backend can produce more than a pipeful
    # of warnings before its output. Its diagnostics are sanitized as well.
    backend_dir = root / "backend"
    backend_dir.mkdir()
    backend = backend_dir / "objdump"
    backend.write_text("#!/usr/bin/python3\n"
                       "import os\n"
                       "os.write(2, b'x' * 100000 + b'\\x1b[31m')\n"
                       "os.write(1, b'hello\\x1b[32m\\n')\n")
    backend.chmod(0o755)
    result = run(obj, env={**os.environ, "PATH": str(backend_dir)}, timeout=10)
    assert result.returncode == 0
    assert result.stdout == b"hello?[32m\n"
    assert len(result.stderr) == 100005 and b"\x1b" not in result.stderr
    backend.write_text("#!/usr/bin/python3\n"
                       "import os\n"
                       "os.write(1, b'partial output')\n"
                       "os.write(2, b'failure\\x1b[31m\\n')\n"
                       "raise SystemExit(1)\n")
    result = run(obj, env={**os.environ, "PATH": str(backend_dir)}, timeout=10)
    assert result.returncode != 0 and not result.stdout
    assert b"failure?[31m" in result.stderr and b"\x1b" not in result.stderr

    # A real terminal selects the TTyPack viewer; wait for its status bar
    # before sending a quit key so startup negotiation cannot consume it.
    master, slave = pty.openpty()
    process = subprocess.Popen([tool, str(obj)], stdin=slave, stdout=slave,
                               stderr=slave, env={**os.environ, "TERM": "xterm"})
    os.close(slave)
    screen = bytearray()
    deadline = time.monotonic() + 10
    try:
        while b"q quit" not in screen and time.monotonic() < deadline:
            if select.select([master], [], [], 0.2)[0]:
                screen.extend(os.read(master, 65536))
            if process.poll() is not None:
                break
        assert b"q quit" in screen, bytes(screen[-1000:])
        os.write(master, b"q")
        assert process.wait(timeout=10) == 0
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        os.close(master)
