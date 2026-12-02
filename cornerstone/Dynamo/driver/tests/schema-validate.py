#!/usr/bin/env python3
"""Validate one Dynamo.toml against the pinned dynamo-ir/v1 schema.

Standalone helper used by driver/tests/run.sh to check that a bare
`dynamo init` project is schema-valid before any referenced files exist
(`dynamo check` also verifies referenced files, which a skeleton has not
created yet). Uses the same documented Python bridge (tomllib + jsonschema).
"""
import json
import os
import sys

try:
    import tomllib
except ModuleNotFoundError:  # pragma: no cover
    sys.exit("tomllib unavailable")

try:
    import jsonschema
except ModuleNotFoundError:  # pragma: no cover
    sys.exit("jsonschema unavailable")

DRIVER_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCHEMA = os.path.join(DRIVER_DIR, "schema", "dynamo-ir-v1.schema.json")


def main(argv):
    if len(argv) != 1:
        sys.exit("usage: schema-validate.py Dynamo.toml")
    with open(argv[0], "rb") as f:
        doc = tomllib.load(f)
    with open(SCHEMA, "r", encoding="utf-8") as f:
        schema = json.load(f)
    errors = sorted(
        jsonschema.Draft202012Validator(schema).iter_errors(doc),
        key=lambda e: list(e.path),
    )
    for e in errors:
        where = "/".join(str(p) for p in e.path) or "<root>"
        print("schema error: %s: %s" % (where, e.message), file=sys.stderr)
    sys.exit(1 if errors else 0)


if __name__ == "__main__":
    main(sys.argv[1:])
