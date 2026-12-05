"""Test the Domainlet runner, direct worker IPC, and real BubbleWrap execution."""
import importlib.util
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import zlib

BASE = pathlib.Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("run_domainlet", BASE / "tools/run_domainlet.py")
loader = importlib.util.module_from_spec(spec)
spec.loader.exec_module(loader)
WORKER = None
KERNEL = None
SAMPLE_PATH = BASE / "examples/ClampDomainlet.tly"
SAMPLE = SAMPLE_PATH.read_bytes()
SAMPLE_HEADER = SAMPLE[:SAMPLE.index(b"\n", SAMPLE.index(b"{!prepare:")) + 1]
CLAMP_RESULT = f"clamp=10; adler32={zlib.adler32(b'hello')}\n".encode()


class DomainletTests(unittest.TestCase):
    def test_parser_and_allowlist(self):
        name, lua = loader.parse(SAMPLE)
        self.assertEqual(name, "Clamp")
        self.assertIn(b"local K = tilly.domainlet.kernel", lua)
        self.assertNotIn(b"{!", lua)
        for before, after in (
            (b"CCAMR", b"AnyLua"),
            (b"Fallback=Mote", b"Fallback=none"),
            (b"sandbox: true", b"sandbox: false"),
            (b"Millstone", b"ArbitraryPath"),
            (b"match[1]", b"match[2]"),
            (b"^mulib-", b"^evil-"),
        ):
            with self.subTest(after=after):
                with self.assertRaises(loader.DomainletError):
                    loader.parse(SAMPLE.replace(before, after))
        for invalid in (SAMPLE + b"\nG:Eval{}", b"\x00" + SAMPLE, b"\xff" + SAMPLE,
                        SAMPLE.rstrip()[:-1], SAMPLE_HEADER + b" \n}\n"):
            with self.subTest(invalid=invalid), self.assertRaises(loader.DomainletError):
                loader.parse(invalid)

    def test_parser_compatibility_and_size_boundary(self):
        selector = b'"^mulib-([a-z0-9][a-z0-9-]*)[.]h$", match[1]'
        name, lua = loader.parse(SAMPLE)
        self.assertEqual(loader.parse(SAMPLE.replace(selector, b'"adler32"')), (name, lua))
        self.assertEqual(loader.parse(SAMPLE.replace(b"\n", b"\r\n")),
                         (name, lua[:-1].replace(b"\n", b"\r\n") + b"\n"))

        padding = b"x" * (loader.MAX_FILE - len(SAMPLE) - len(b"\n--"))
        at_limit = SAMPLE.replace(b"\n}", b"\n--" + padding + b"\n}")
        self.assertEqual(len(at_limit), loader.MAX_FILE)
        self.assertEqual(loader.parse(at_limit)[0], name)
        with self.assertRaisesRegex(loader.DomainletError, "exceeds 64 KiB"):
            loader.parse(at_limit + b"\n")

    def test_resource_limits_respect_inherited_limits(self):
        r = loader.resource
        inherited = {
            r.RLIMIT_AS: (128 * 1024 * 1024, r.RLIM_INFINITY),
            r.RLIMIT_NOFILE: (32, 48),
        }
        with mock.patch.object(r, "getrlimit", side_effect=lambda kind: inherited.get(
            kind, (r.RLIM_INFINITY, r.RLIM_INFINITY)
        )), mock.patch.object(r, "setrlimit") as setrlimit:
            loader.set_limits()
        setrlimit.assert_has_calls([
            mock.call(r.RLIMIT_CORE, (0, 0)),
            mock.call(r.RLIMIT_AS, (128 * 1024 * 1024, 256 * 1024 * 1024)),
            mock.call(r.RLIMIT_FSIZE, (1024 * 1024, 1024 * 1024)),
            mock.call(r.RLIMIT_CPU, (4, 4)),
            mock.call(r.RLIMIT_NOFILE, (32, 48)),
        ])

    def test_sandbox_arguments(self):
        with mock.patch.object(pathlib.Path, "is_file", return_value=True), \
             mock.patch.object(loader.os, "access", return_value=True):
            argv = loader.sandbox_argv(pathlib.Path("/worker with space"), pathlib.Path("/kernel"))
        self.assertEqual(argv[0], "/usr/bin/bwrap")
        for flag in ("--unshare-all", "--unshare-user", "--disable-userns", "--die-with-parent",
                     "--new-session", "--clearenv"):
            self.assertIn(flag, argv)
        self.assertEqual(argv[argv.index("--cap-drop") + 1], "ALL")
        self.assertEqual(argv[argv.index("--chdir") + 1], "/")
        self.assertEqual(argv[argv.index("--ro-bind"):], [
            "--ro-bind", "/worker with space", "/domainlet-worker",
            "--ro-bind", "/kernel", "/domainlet-kernel",
            "--remount-ro", "/", "--", "/domainlet-worker", "/domainlet-kernel",
        ])

    def test_missing_sandbox_does_not_launch_worker(self):
        with mock.patch.object(loader.os, "access", return_value=False), \
             mock.patch.object(loader.subprocess, "run") as run:
            with self.assertRaisesRegex(loader.DomainletError, "Mote fallback is not implemented"):
                loader.run_sandboxed(pathlib.Path("/worker"), pathlib.Path("/kernel"), b"return 1")
        run.assert_not_called()

    def test_sandbox_wall_clock_timeout_and_launch_failure(self):
        worker, kernel = pathlib.Path("/worker"), pathlib.Path("/kernel")
        argv = ["/usr/bin/bwrap"]
        for error, message in (
            (subprocess.TimeoutExpired(argv, 6), "sandbox timed out"),
            (subprocess.SubprocessError("pre-exec failed"), "cannot launch sandbox"),
            (OSError("cannot execute BubbleWrap"), "cannot launch sandbox"),
        ):
            with self.subTest(error=error), mock.patch.object(loader, "sandbox_argv", return_value=argv), \
                 mock.patch.object(loader.subprocess, "run", side_effect=error) as run:
                with self.assertRaisesRegex(loader.DomainletError, message + "; no unsandboxed fallback"):
                    loader.run_sandboxed(worker, kernel, b"return 1")
                run.assert_called_once()

    def test_sandbox_reply_framing(self):
        lua = b"return 1"
        worker, kernel = pathlib.Path("/worker"), pathlib.Path("/kernel")
        argv = ["/usr/bin/bwrap"]

        def fake_run(command, *, stdin, stdout, stderr, timeout, env, close_fds, preexec_fn):
            self.assertEqual(command, argv)
            self.assertEqual(stdin.read(), lua)
            self.assertEqual(timeout, 6)
            self.assertEqual(env, {})
            self.assertTrue(close_fds)
            self.assertIs(preexec_fn, loader.set_limits)
            stdout.write(reply)
            stderr.write(diagnostic)
            return subprocess.CompletedProcess(command, status)

        for reply, diagnostic, status, error in (
            (b"", b"", 0, None),
            (b"\n", b"", 0, None),
            (b"x\x00\n\xff\n", b"", 0, None),
            (b"x" * 4096 + b"\n", b"", 0, None),
            (b"x" * 4097 + b"\n", b"", 0, "exceeds 4096 bytes"),
            (b"partial reply", b"", 0, "missing final newline"),
            (b"unused output\n", b"", -9, "exit status -9"),
            (b"unused output\n", b"failed:\n\x1b", 1, r"failed:\\n\\x1b"),
        ):
            with self.subTest(status=status, error=error), \
                 mock.patch.object(loader, "sandbox_argv", return_value=argv), \
                 mock.patch.object(loader.subprocess, "run", side_effect=fake_run):
                if error is None:
                    self.assertEqual(loader.run_sandboxed(worker, kernel, lua), reply)
                else:
                    with self.assertRaisesRegex(loader.DomainletError, error):
                        loader.run_sandboxed(worker, kernel, lua)

    def test_worker_ipc_and_example(self):
        if not (WORKER and KERNEL):
            self.skipTest("pass trusted executable paths to exercise worker IPC")
        _, lua = loader.parse(SAMPLE)
        worker = [str(WORKER), str(KERNEL)]
        result = subprocess.run(worker, input=lua, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout, CLAMP_RESULT)
        data = bytes([0, 65, 255])
        binary = b'return tilly.domainlet.kernel.adler32("\\000A\\255")\n'
        result = subprocess.run(worker, input=binary, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(int(result.stdout), zlib.adler32(data))
        for body in (b"return tilly.domainlet.kernel.loadlib('/tmp/library')",
                     b"return tilly.domainlet.kernel.adler32(42)",
                     b"return os.execute('printf unsafe')",
                     b"return {}",
                     b"return function() end",
                     b'return "' + b"x" * 4097 + b'"',
                     b"while true do end"):
            with self.subTest(body=body[:64], size=len(body)):
                result = subprocess.run(worker, input=body, capture_output=True, timeout=5)
                self.assertNotEqual(result.returncode, 0, result.stdout)
                self.assertEqual(result.stdout, b"")
        for body, expected in (
            (b"return nil", b""),
            (b'return ""', b"\n"),
            (b'return "a\\000b\\n"', b"a\x00b\n\n"),
            (b'return "' + b"x" * 4096 + b'"', b"x" * 4096 + b"\n"),
        ):
            with self.subTest(body=body[:32], size=len(body)):
                result = subprocess.run(worker, input=body, capture_output=True, timeout=5)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stdout, expected)

    def test_worker_kernel_call_limit(self):
        if not (WORKER and KERNEL):
            self.skipTest("pass trusted executable paths to exercise worker IPC")
        for count in (32, 33):
            lua = (
                "local checksum\n"
                f"for i = 1, {count} do\n"
                '  checksum = tilly.domainlet.kernel.adler32("")\n'
                "end\n"
                "return checksum\n"
            ).encode()
            with self.subTest(count=count):
                result = subprocess.run([WORKER, KERNEL], input=lua, capture_output=True, timeout=5)
                if count == 32:
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stdout, b"1\n")
                else:
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, b"")
                    self.assertIn(b"Domainlet kernel call limit exceeded", result.stderr)

    def test_worker_rejects_malformed_kernel_replies(self):
        if not WORKER:
            self.skipTest("pass a trusted worker to exercise reply validation")
        lua = b'return tilly.domainlet.kernel.adler32("")\n'
        with tempfile.TemporaryDirectory() as directory:
            helper = pathlib.Path(directory) / "fixture-kernel"
            for reply in ("4294967296\\n", "1\\n2\\n", "1"):
                with self.subTest(reply=reply):
                    helper.write_text(f"#!/bin/sh\nprintf '{reply}'\n", encoding="ascii")
                    helper.chmod(0o700)
                    result = subprocess.run([WORKER, helper], input=lua, capture_output=True, timeout=5)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, b"")
                    self.assertIn(b"invalid adler32 response", result.stderr)

    def test_real_bubblewrap_or_fail_closed(self):
        if not (WORKER and KERNEL):
            self.skipTest("pass trusted executable paths to exercise host sandbox")
        command = [sys.executable, str(BASE / "tools/run_domainlet.py"),
                   "--worker", str(WORKER), "--kernel", str(KERNEL)]
        proc = subprocess.run([*command, str(SAMPLE_PATH)], capture_output=True, timeout=10)
        if proc.returncode:
            self.assertEqual(proc.stdout, b"")
            if proc.stderr.startswith(b"tilly domainlet: BubbleWrap is unavailable; "
                                      b"Mote fallback is not implemented"):
                self.skipTest("BubbleWrap is unavailable; fail-closed verified")
            # Match errors from BubbleWrap setup, not worker errors reported by the runner.
            prefix = (rb"^tilly domainlet: sandbox or Domainlet failed; no unsandboxed fallback "
                      rb"\(Mote is not implemented\): ['\"]bwrap: ")
            self.assertRegex(proc.stderr, prefix + rb".*("
                             rb"namespace.*(not permitted|denied|disabled)|"
                             rb"No permissions to create a new namespace|"
                             rb"Unknown option --disable-userns|"
                             rb"--disable-userns.*setuid)")
            self.skipTest(f"BubbleWrap is unavailable on this host: {proc.stderr.decode().strip()}")
        self.assertEqual(proc.stdout, CLAMP_RESULT)

        with tempfile.TemporaryDirectory() as directory:
            bad_program = pathlib.Path(directory) / "BadDomainlet.tly"
            bad_program.write_bytes(SAMPLE_HEADER + b"return tilly.domainlet.kernel.adler32(42)\n}\n")
            proc = subprocess.run([*command, str(bad_program)], capture_output=True, timeout=10)
        self.assertEqual(proc.returncode, 1)
        self.assertEqual(proc.stdout, b"")
        self.assertIn(b"adler32 expects one byte string", proc.stderr)
        self.assertIn(b"no unsandboxed fallback", proc.stderr)


if __name__ == "__main__":
    if len(sys.argv) >= 3 and not any(arg.startswith("-") for arg in sys.argv[1:3]):
        WORKER, KERNEL = (pathlib.Path(x).resolve(strict=True) for x in sys.argv[1:3])
        del sys.argv[1:3]
    unittest.main()
