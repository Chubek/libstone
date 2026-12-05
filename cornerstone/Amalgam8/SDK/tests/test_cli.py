"""Tests for the ``python -m am8sdk`` command-line interface."""
import contextlib
import io
import sys
import pathlib
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]))  # SDK dir
import am8sdk as a
from am8sdk import cli

D = a.default_targets_dir()   # resolves to cornerstone/Amalgam8/targets
FIX = pathlib.Path(__file__).resolve().parents[1] / "examples"


class TestCli(unittest.TestCase):
    def _run(self, argv):
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(buf):
            rc = cli.main(argv)
        return rc, buf.getvalue()

    # NOTE: ``--targets`` is a *global* argparse option, so it must appear
    # before the subcommand token (argparse rejects it after the subcommand).
    def test_targets_command(self):
        rc, _ = self._run(["--targets", str(D), "targets"])
        self.assertEqual(rc, 0)

    def test_validate_command(self):
        rc, _ = self._run(["--targets", str(D), "validate", "--schema",
                           str(a.default_schema_path(D))])
        self.assertEqual(rc, 0)

    def test_adapt_command_writes_file(self):
        with tempfile.TemporaryDirectory() as td:
            out = pathlib.Path(td) / "out.h"
            rc, _ = self._run(["--targets", str(D), "adapt", "--target", "C",
                               "--from-am8", str(FIX / "minimal.am8"),
                               "-o", str(out)])
            self.assertEqual(rc, 0)
            self.assertTrue(out.exists())
            self.assertTrue(out.read_text(encoding="utf-8").strip())


if __name__ == "__main__":
    unittest.main()
