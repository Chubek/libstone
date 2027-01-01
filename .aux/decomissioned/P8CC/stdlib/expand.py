#!/usr/bin/env python3
"""Insert bundled P8CC library declarations at explicit source markers."""

import argparse
from pathlib import Path
import sys


LIBRARY = Path(__file__).resolve().parent
FRAGMENTS = {
    b"// p8cc:stdlib base": "base.p8inc",
    b"// p8cc:stdlib os": "os.p8inc",
}


def expand(source):
    seen = set()
    chunks = []
    for line_number, line in enumerate(source.splitlines(keepends=True), 1):
        marker = line.strip(b" \t\r\n")
        if not marker.startswith(b"// p8cc:stdlib "):
            chunks.append(line)
            continue
        if marker not in FRAGMENTS:
            raise ValueError(f"line {line_number}: unknown P8CC standard library fragment")
        if marker in seen:
            raise ValueError(f"line {line_number}: duplicate P8CC standard library fragment")
        seen.add(marker)
        chunks.extend((line.rstrip(b"\r\n"), b"\n", (LIBRARY / FRAGMENTS[marker]).read_bytes(), b"\n"))
    if not seen:
        raise ValueError("expected a // p8cc:stdlib marker")
    return b"".join(chunks)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    args = parser.parse_args()
    try:
        sys.stdout.buffer.write(expand(args.source.read_bytes()))
    except (OSError, ValueError) as error:
        print(f"{parser.prog}: {args.source}: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
