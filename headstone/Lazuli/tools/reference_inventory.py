#!/usr/bin/env python3
"""Inventory the repository RubySpec reference tree, without running its code."""
import argparse
import collections
import json
import pathlib
import subprocess

BASE = "02fb32a743268187253628c57ee56b65aa02f54c"
PREFIX = ".aux/sources-of-truth/ruby/spec"

def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], text=True)

def inventory(root, revision):
    revision = git(root, "rev-parse", revision).strip()
    oid = git(root, "rev-parse", f"{revision}:{PREFIX}").strip()
    all_paths = git(root, "ls-tree", "-r", "--name-only", revision, PREFIX).splitlines()
    paths = [p[len(PREFIX)+1:] for p in all_paths if p.endswith("_spec.rb")]
    groups = collections.Counter()
    modules = collections.defaultdict(collections.Counter)
    for path in paths:
        parts = path.split("/")
        groups[parts[0]] += 1
        if parts[0] in ("core", "library") and len(parts) >= 3:
            modules[parts[0]][parts[1]] += 1
    return {
        "source_commit": revision, "source_tree": oid, "path": PREFIX,
        "reference_version": "Ruby 3.3 and newer (vendored ruby/spec README)",
        "spec_files": len(paths), "groups": dict(sorted(groups.items())),
        "core_by_class": dict(sorted(modules["core"].items())),
        "stdlib_by_module": dict(sorted(modules["library"].items())),
        "executed_by_inventory": 0,
        "note": "Inventory is not test coverage. MSpec execution requires a compatible runtime.",
    }

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[3])
    parser.add_argument("--revision", default=BASE)
    parser.add_argument("--verify", type=pathlib.Path, help="compare generated inventory to stored JSON")
    args = parser.parse_args()
    result = inventory(args.root, args.revision)
    if args.verify:
        if result != json.loads(args.verify.read_text()):
            raise SystemExit("reference inventory mismatch")
        print("RubySpec reference inventory verified")
    else:
        print(json.dumps(result, indent=2, sort_keys=True))

if __name__ == "__main__":
    main()
