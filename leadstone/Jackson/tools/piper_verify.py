#!/usr/bin/env python3
"""Verify a Piper install target.

Imports each requested module with the target directory on sys.path and writes
a JSON record. Runs inside the build sandbox, so it only observes what the
install node actually produced.
"""
from __future__ import annotations

import argparse
import importlib
import json
import sys
from pathlib import Path


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--record", type=Path,
                        help="write the JSON record here (default: stdout)")
    parser.add_argument("modules", nargs="*")
    options = parser.parse_args(argv)

    target = options.target.resolve()
    sys.path.insert(0, str(target))

    imported: dict[str, str] = {}
    failures: dict[str, str] = {}
    for name in options.modules:
        try:
            module = importlib.import_module(name)
            imported[name] = getattr(module, "__version__", "unknown")
        except Exception as error:            # noqa: BLE001 - report, do not mask
            failures[name] = f"{type(error).__name__}: {error}"

    record = {"version": 1, "target": str(target),
              "imported": imported, "failed": failures}
    if options.record:
        options.record.parent.mkdir(parents=True, exist_ok=True)
        options.record.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n",
                                  encoding="utf-8")
    else:
        print(json.dumps(record, indent=2, sort_keys=True))

    for name in imported:
        print(f"ok      {name} {imported[name]}", file=sys.stderr)
    for name, reason in failures.items():
        print(f"failed  {name}: {reason}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
