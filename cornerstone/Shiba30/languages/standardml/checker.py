#!/usr/bin/env python3
"""Elaborate one Standard ML compilation unit without evaluating it."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


MAGIC = b"SHIBA30-CHECK/1\n"
SOURCE_LIMIT = 8 * 1024 * 1024
LOCATION = re.compile(rb"^Error: source\.sml (\d{1,9})\.(\d{1,9})(?:-\d{1,9}\.\d{1,9})?\.[ \t]*$", re.M)
NEWLINE = re.compile(rb"\r\n|[\r\n]")


def byte_offset(source, line, column):
    """MLton reports one-based lines and byte columns, including literal tabs."""
    begin = 0
    for newline in NEWLINE.finditer(source):
        if line <= 1:
            return min(begin + max(column - 1, 0), newline.start())
        begin = newline.end()
        line -= 1
    return min(begin + max(column - 1, 0), len(source)) if line <= 1 else len(source)


def diagnostic(source, output):
    first = LOCATION.search(output)
    if first is None:
        return b"INCOMPLETE\n"
    next_diagnostic = re.search(rb"^(?:Error|Warning): ", output[first.end():], re.M)
    end = first.end() + next_diagnostic.start() if next_diagnostic else len(output)
    detail = output[first.end():end].strip()[:2048] or b"Standard ML elaboration failed"
    message = detail.decode("utf-8", "replace").replace("\0", "\ufffd").encode("utf-8")
    # A compiler-specific (*#line ... *) comment can remap the physical
    # location; a remapped position is not a reliable original byte offset.
    offset = 0 if b"(*#line" in source else byte_offset(source, *map(int, first.groups()))
    return b"ERROR\t%d\t%s\n" % (offset, message.hex().encode("ascii"))


def check(source):
    mlton = shutil.which("mlton")
    if not mlton or len(source) > SOURCE_LIMIT:
        return b"INCOMPLETE\n"
    try:
        with tempfile.TemporaryDirectory(prefix="shiba30-sml-") as directory:
            Path(directory, "source.sml").write_bytes(source)
            result = subprocess.run(
                [os.path.abspath(mlton), "-stop", "tc", "source.sml"],
                cwd=directory,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                env={**os.environ, "LC_ALL": "C"},
                timeout=25,
                check=False,
            )
    except (OSError, subprocess.TimeoutExpired):
        return b"INCOMPLETE\n"
    if result.returncode == 0:
        return b"CHECKED\n"
    return diagnostic(source, result.stdout)


if __name__ == "__main__":
    sys.stdout.buffer.write(MAGIC + check(sys.stdin.buffer.read(SOURCE_LIMIT + 1)))
