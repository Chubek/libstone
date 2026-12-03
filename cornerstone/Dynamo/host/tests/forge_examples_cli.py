#!/usr/bin/env python3
"""CLI test for the sizable 'Forge' worked project (examples 10-12).

Runs the additive `dynamo semantic <FILE.sem.json>` verb against every public
semantic declaration in the Forge project and checks the canonical-model report.

Usage:
    python3 forge_examples_cli.py <dynamo_driver> <dynamo_semantic_binary> <examples_dir>
"""
import json
import os
import subprocess
import sys

failures = 0


def check(cond, what):
    global failures
    if cond:
        print("PASS: " + what)
    else:
        print("FAIL: " + what)
        failures += 1


def main(argv):
    if len(argv) != 3:
        print("usage: forge_examples_cli.py <dynamo_driver> "
              "<dynamo_semantic_binary> <examples_dir>", file=sys.stderr)
        return 2

    driver, binary, examples = argv
    env = os.environ.copy()
    env["DYNAMO_SEMANTIC_BINARY"] = binary

    cases = [
        (os.path.join(examples, "10-forge-ir", "forge.sem.json"), "forge", 34),
        (os.path.join(examples, "12-forge-lowering", "mirth.sem.json"), "mirth", 34),
        (os.path.join(examples, "12-forge-lowering", "stackvm.sem.json"), "stackvm", 22),
    ]
    for path, name, ops in cases:
        proc = subprocess.run([sys.executable, driver, "semantic", path],
                              env=env, capture_output=True, text=True)
        ok = proc.returncode == 0
        report = None
        try:
            report = json.loads(proc.stdout)
        except Exception:
            ok = False
        check(ok, f"dynamo semantic {name} returns 0")
        check(bool(report) and report.get("protocol") == "dynamo.semantic-report/v1",
              f"{name}: report protocol")
        check(bool(report) and report.get("name") == name, f"{name}: report name")
        check(bool(report) and report.get("op_count") == ops,
              f"{name}: op_count == {ops}")
        check(bool(report) and report.get("validation_ok") is True,
              f"{name}: validation_ok true")
        check(bool(report) and len(report.get("operations", [])) == ops,
              f"{name}: operations array length == {ops}")

    print("ALL PASS" if failures == 0 else f"{failures} FAILURE(S)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
