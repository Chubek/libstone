#!/usr/bin/env python3
"""CLI test for the `dynamo semantic <FILE>` driver verb (W1).

Usage:
    python3 semantic_cli.py <dynamo_driver> <dynamo_semantic_binary> <example_dir>

Sets DYNAMO_SEMANTIC_BINARY to the supplied binary (arg2) in the child env,
runs `<driver> semantic <example_dir>/dialect.sem.json`, and checks:
  * returncode 0 and stdout contains the report protocol and '"wave"';
  * a nonexistent file path makes the verb return nonzero.
A00 registers this after merge with $<TARGET_FILE:dynamo-semantic>.
"""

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
        print("usage: semantic_cli.py <dynamo_driver> <dynamo_semantic_binary> "
              "<example_dir>", file=sys.stderr)
        return 2

    driver, binary, example_dir = argv
    sem_path = os.path.join(example_dir, "dialect.sem.json")

    env = os.environ.copy()
    env["DYNAMO_SEMANTIC_BINARY"] = binary

    proc = subprocess.run(
        [sys.executable, driver, "semantic", sem_path],
        env=env, capture_output=True, text=True,
    )
    check(proc.returncode == 0,
          "dynamo semantic returns 0 on a valid .sem.json (rc=%d)" % proc.returncode)
    check("dynamo.semantic-report/v1" in proc.stdout,
          "stdout contains the report protocol")
    check('"wave"' in proc.stdout,
          'stdout contains the model name "wave"')

    missing = os.path.join(example_dir, "DOES_NOT_EXIST.sem.json")
    proc2 = subprocess.run(
        [sys.executable, driver, "semantic", missing],
        env=env, capture_output=True, text=True,
    )
    check(proc2.returncode != 0,
          "dynamo semantic returns nonzero for a nonexistent file (rc=%d)"
          % proc2.returncode)

    print("ALL PASS" if failures == 0 else "SOME FAILURES")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
