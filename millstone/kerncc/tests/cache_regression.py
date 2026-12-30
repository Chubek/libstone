#!/usr/bin/env python3
"""Run with: python3 tests/cache_regression.py build/kerncc"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

tool = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory(prefix="kerncc-cache-", dir="/tmp/opencode") as tmp:
    root = Path(tmp)
    cache, src, out = root / "cache", root / "input.c", root / "output"
    def run(*args, ok=True):
        p = subprocess.run([str(tool), "--cache-dir", str(cache), *map(str, args),
                            str(src), "-o", str(out)], capture_output=True)
        assert (p.returncode == 0) == ok, p.stderr.decode()
        return out.read_bytes() if ok else None
    def entries():
        return sorted(cache.iterdir()) if cache.exists() else []
    src.write_text("int foo(void) { return 1; }\n")
    first = run()
    assert len(entries()) == 1
    entry = entries()[0]
    original_stat = entry.stat()
    assert run() == first
    assert entry.stat().st_ino == original_stat.st_ino  # real hit, no rewrite
    assert run("--analysis") != first
    assert len(entries()) == 2
    assert run("--binary") != first
    assert len(entries()) == 3
    entry.write_bytes(b"corrupt")
    assert run() == first
    assert entry.read_bytes() != b"corrupt"
    entry.unlink()
    assert run() == first
    src.write_text("int foo(void) { return 2; }\n")
    assert run() != first
    assert len(entries()) == 4
    before = len(entries())
    header = root / "value.h"
    header.write_text("#define VALUE 3\n")
    src.write_text('#include "value.h"\nint foo(void) { return VALUE; }\n')
    included = run()
    header.write_text("#define VALUE 4\n")
    assert run() != included
    assert len(entries()) == before
    # A newly shadowing header must also be observed, not a cached resolution.
    inc = root / "inc"
    inc.mkdir()
    (inc / "value.h").write_text("#define VALUE 5\n")
    header.unlink()
    from_inc = run("-I", inc)
    header.write_text("#define VALUE 6\n")
    assert run("-I", inc) != from_inc
    assert len(entries()) == before
    src.write_text("int foo(void) { return 1; }\n")
    run("-D", "X=1")
    run("--system-includes")
    assert len(entries()) == before
    prefix = root / "prefix"
    prefix.write_text("int bar(void) { return 1; }\n")
    filtered = run("--filter-prefix", prefix)
    prefix.write_text("int bar(void) { return 2; }\n")
    assert run("--filter-prefix", prefix) != filtered
    assert len(entries()) == before
    # Changing the executable at the same path changes the key.
    original_tool = tool
    tool = root / "kerncc"
    shutil.copy2(original_tool, tool)
    os.environ["LD_LIBRARY_PATH"] = str(original_tool.parent) + ":" + os.environ.get("LD_LIBRARY_PATH", "")
    run()
    assert len(entries()) == before + 1
    with tool.open("ab") as f:
        f.write(b"identity-change")
    run()
    assert len(entries()) == before + 2
    src.write_text("int foo(void) { return 9; }\n")
    def concurrent_compile(i):
        target = root / ("parallel-" + str(i))
        p = subprocess.run([str(tool), "--cache-dir", str(cache), str(src),
                            "-o", str(target)], capture_output=True)
        assert p.returncode == 0, p.stderr.decode()
        return target.read_bytes()
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(concurrent_compile, range(4)))
    assert all(result == results[0] for result in results)
    assert run() == results[0]
    before = len(entries())
    # Untrusted cache directory is silently bypassed.
    os.chmod(cache, 0o755)
    src.write_text("int foo(void) { return 7; }\n")
    run()
    assert len(entries()) == before
    print("cache regression checks passed")
