"""Contract tests for the standalone shell wrappers; run with python3."""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


BIN = Path(__file__).resolve().parents[1] / "bin"
COMMANDS = (
    "dump", "to-sexp", "from-sexp", "spec", "link-rel",
    "link-static", "link-spec", "host-link",
)


class WrapperTests(unittest.TestCase):
    def test_forwarding_and_exit_status(self):
        with tempfile.TemporaryDirectory(prefix="objchain wrappers ") as directory:
            path = Path(directory)
            # The fake executables record argv in JSON, including empty strings.
            fake = (
                "#!/usr/bin/python3\n"
                "import json, os, sys\n"
                "print(json.dumps([os.path.basename(sys.argv[0]), *sys.argv[1:]]))\n"
                "sys.exit(int(os.environ['FAKE_STATUS']))\n"
            )
            for name in ("objchain", "objchain-objdump"):
                executable = path / name
                executable.write_text(fake, encoding="utf-8")
                executable.chmod(0o755)
            env = dict(os.environ, PATH=str(path), FAKE_STATUS="37")
            env.pop("OBJCHAIN_BIN", None)
            env.pop("OBJCHAIN_OBJDUMP_BIN", None)
            arguments = ["", "space in name", "-leading", "a'\"$*;b", "line\nbreak"]
            wrappers = [(f"objchain-{name}", ["objchain", name]) for name in COMMANDS]
            wrappers.append(("objchain-view", ["objchain-objdump"]))
            for wrapper, prefix in wrappers:
                for args in ([], arguments):
                    with self.subTest(wrapper=wrapper, args=args):
                        result = subprocess.run(
                            [str(BIN / wrapper), *args], env=env,
                            text=True, capture_output=True, check=False,
                        )
                        self.assertEqual(result.returncode, 37, result.stderr)
                        self.assertEqual(json.loads(result.stdout), prefix + args)

            env.update(OBJCHAIN_BIN=str(path / "objchain"),
                       OBJCHAIN_OBJDUMP_BIN=str(path / "objchain-objdump"),
                       PATH="/nonexistent")
            for wrapper, prefix in wrappers:
                with self.subTest(wrapper=wrapper, selection="override"):
                    result = subprocess.run(
                        [str(BIN / wrapper), *arguments], env=env,
                        text=True, capture_output=True, check=False,
                    )
                    self.assertEqual(result.returncode, 37, result.stderr)
                    self.assertEqual(json.loads(result.stdout), prefix + arguments)

    def test_missing_executable_is_an_error(self):
        with tempfile.TemporaryDirectory() as directory:
            env = dict(os.environ, PATH=directory)
            env.pop("OBJCHAIN_BIN", None)
            env.pop("OBJCHAIN_OBJDUMP_BIN", None)
            for wrapper in ("objchain-dump", "objchain-view"):
                with self.subTest(wrapper=wrapper):
                    result = subprocess.run(
                        [str(BIN / wrapper)], env=env, capture_output=True, check=False,
                    )
                    self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main()
