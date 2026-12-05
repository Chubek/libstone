#!/usr/bin/env python3
"""Standalone unittest runner for the Amalgam8 SDK test suite.

Designed to be invoked from *any* working directory (ctest runs from the
build tree), without requiring ``PYTHONPATH`` or any third-party packages::

    python3 /path/to/SDK/tests/run.py

It inserts the SDK directory into ``sys.path`` so ``import am8sdk`` works,
runs unittest discovery over this directory, prints a concise summary and
exits 0 on success / 1 on failure.
"""
import pathlib
import sys
import unittest

HERE = pathlib.Path(__file__).resolve().parent          # .../SDK/tests
SDK = HERE.parent                                       # .../SDK
sys.path.insert(0, str(SDK))


def main():
    loader = unittest.TestLoader()
    suite = loader.discover(start_dir=str(HERE), pattern="test_*.py",
                            top_level_dir=str(SDK))
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    failures = len(result.failures) + len(result.errors)
    print(f"am8sdk tests: {result.testsRun} run, {failures} failure(s), "
          f"{len(result.skipped)} skipped")
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    raise SystemExit(main())
