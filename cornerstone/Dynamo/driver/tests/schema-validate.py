#!/usr/bin/env python3
"""Validate one Dynamo.toml against the pinned dynamo-ir/v1 schema.

Standalone helper used by driver/tests/run.sh to check that a bare
`dynamo init` project is schema-valid before any referenced files exist
(`dynamo check` also verifies referenced files, which a skeleton has not
created yet). Uses the driver's Valijson-backed validation.
"""
import os
import runpy
import sys

try:
    import tomllib
except ModuleNotFoundError:  # pragma: no cover
    sys.exit("tomllib unavailable")

DRIVER_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
driver = runpy.run_path(os.path.join(DRIVER_DIR, "dynamo"))


def main(argv):
    if len(argv) != 1:
        sys.exit("usage: schema-validate.py Dynamo.toml")
    with open(argv[0], "rb") as f:
        doc = tomllib.load(f)
    diagnostics = []
    ok = driver["validate_schema"](doc, diagnostics)
    for diagnostic in diagnostics:
        print(diagnostic.message, file=sys.stderr)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main(sys.argv[1:])
