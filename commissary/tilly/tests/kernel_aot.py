"""Integration test: run Amalgam8, the system compiler, and the native helper."""

from functools import partial
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[3]
TOOL = ROOT / "commissary/tilly/tools/precompile_kernel.py"
TARGET = Path("cornerstone/Amalgam8/targets/Tilly.t")
PARADIGM = Path("cornerstone/Amalgam8/targets/ti/Kernel.ti")
HEADER = Path("millstone/kernels/mulib-adler32.h")
LIMIT = 1 << 20


def executable(path, commands):
    path.write_text("#!/bin/sh\n" + commands, encoding="utf-8")
    path.chmod(0o700)
    return path


def precompile(work, driver, output, *options, root=ROOT, env=None):
    return subprocess.run(
        [sys.executable, TOOL, "--amalgam8", driver, "--repo-root", root,
         f"--output={output}", *options],
        cwd=work, env=env, capture_output=True, timeout=200,
    )


def check_failure(result, diagnostic, work):
    assert result.returncode == 1 and not result.stdout, result
    assert diagnostic in result.stderr and b"Traceback" not in result.stderr, result
    assert not list(work.glob(".tilly-kernel-*")), result


def check_helper(output):
    for data in (b"", b"Wikipedia", b"a\0\xffb", b"x" * 4095, b"x" * 4096,
                 bytes(range(256)) * 17, b"x" * LIMIT):
        got = subprocess.run([output], input=data, capture_output=True, check=True, timeout=5)
        assert got.stdout == f"{zlib.adler32(data)}\n".encode() and not got.stderr, got

    # One extra byte is enough to reject the input even if the sender has not closed it.
    sender, receiver = socket.socketpair()
    with sender, receiver, subprocess.Popen(
        [output], stdin=receiver, stdout=subprocess.PIPE, stderr=subprocess.PIPE
    ) as proc:
        try:
            sender.settimeout(5)
            sender.sendall(b"x" * (LIMIT + 1))
            stdout, stderr = proc.communicate(timeout=5)
        finally:
            proc.kill()
    assert proc.returncode == 65 and not stdout and b"input exceeds limit" in stderr, (
        proc.returncode, stdout, stderr
    )

    fd = os.open(output.parent, os.O_RDONLY)
    try:
        failed_read = subprocess.run([output], stdin=fd, capture_output=True, timeout=5)
    finally:
        os.close(fd)
    assert failed_read.returncode == 74 and not failed_read.stdout, failed_read


def check_partial_failures(build, work, driver, output):
    previous = output.read_bytes()
    original = output.stat()
    bad_driver = executable(work / "partial amalgam8", 'printf partial > "$5"\nexit 23\n')
    bad_compiler = executable(
        work / "partial cc", 'for arg do artifact=$arg; done\nprintf partial > "$artifact"\nexit 24\n'
    )
    empty_driver = executable(work / "empty amalgam8", "exit 0\n")
    no_executable = executable(
        work / "invalid cc", 'for arg do artifact=$arg; done\nprintf partial > "$artifact"\n'
    )
    for am8, options, diagnostic in (
        (bad_driver, (), b"Amalgam8 amalgamation failed"),
        (empty_driver, (), b"did not produce kernel.h"),
        (driver, ("--cc", bad_compiler), b"C compilation failed"),
        (driver, ("--cc", no_executable), b"did not produce an executable"),
        (driver, ("--cc", work / "missing cc"), b"--cc must name a single executable"),
    ):
        check_failure(build(work, am8, output, *options), diagnostic, work)
        assert output.read_bytes() == previous and os.path.samestat(output.stat(), original)
    missing = work / "new helper"
    check_failure(build(work, driver, missing, "--cc", bad_compiler), b"C compilation failed", work)
    assert not missing.exists()


def check_paths_and_descriptors(build, work, driver):
    checkout = work / "source tree"
    for path in (TARGET, PARADIGM, HEADER):
        (checkout / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / path, checkout / path)

    target = checkout / TARGET
    linked_input = work / "linked descriptor"
    os.link(target, linked_input)
    check_failure(build(work, driver, linked_input, root=checkout), b"replace an AOT input", work)
    assert linked_input.samefile(target)

    compiler = executable(work / "protected cc", "exit 0\n")
    check_failure(build(work, driver, compiler, "--cc", compiler),
                  b"replace an AOT input", work)
    link = work / "dangling link"
    link.symlink_to(work / "missing")
    check_failure(build(work, driver, link), b"output must be a regular file", work)
    assert link.is_symlink() and not link.exists()

    check_failure(build(work, driver, f"{compiler}/"), b"--output must name a file", work)
    check_failure(build(work, driver, work / "absent" / "helper"), b"absent", work)
    check_failure(build(work, driver, checkout / "millstone/helper", root=checkout),
                  b"outside the checkout or under a build directory", work)
    (checkout / "build").symlink_to(checkout / "millstone", target_is_directory=True)
    check_failure(build(work, driver, checkout / "build/helper", root=checkout),
                  b"outside the checkout or under a build directory", work)
    assert not (checkout / "millstone/helper").exists()

    (checkout / "build").unlink()
    (checkout / "build").mkdir()
    built = checkout / "build/helper"
    result = build(work, driver, built, root=checkout)
    assert result.returncode == 0 and result.stdout == os.fsencode(built.resolve()) + b"\n", result
    assert not list(built.parent.glob(".tilly-kernel-*"))

    output = work / "unused output"
    bad_selector = build(work, driver, output, "--kernel=unreviewed")
    assert bad_selector.returncode == 2 and b"invalid choice" in bad_selector.stderr, bad_selector
    assert not output.exists()

    contract = json.loads(target.read_text(encoding="utf-8"))
    contract["schema"] = True
    target.write_text(json.dumps(contract), encoding="utf-8")
    check_failure(build(work, driver, output, root=checkout),
                  b"Tilly.t: unexpected Tilly native bridge descriptor", work)
    shutil.copyfile(ROOT / TARGET, target)
    (checkout / PARADIGM).write_text("{ bad json", encoding="utf-8")
    check_failure(build(work, driver, output, root=checkout), b"Kernel.ti:", work)
    shutil.copyfile(ROOT / PARADIGM, checkout / PARADIGM)

    kernels = (checkout / HEADER).parent
    kernels.rename(work / "external kernels")
    kernels.symlink_to(work / "external kernels", target_is_directory=True)
    check_failure(build(work, driver, output, root=checkout), b"inside the checkout", work)
    assert not output.exists()


def main(driver):
    configured_cc = os.environ.get("CC", "cc")
    compiler = shutil.which(configured_cc)
    assert compiler, f"Could not find compiler: {configured_cc!r}"
    compiler = str(Path(compiler).absolute())
    build = partial(precompile, env=dict(os.environ, CC=compiler))
    with tempfile.TemporaryDirectory(prefix="tilly-kernel-test-") as temp:
        work = Path(temp)
        driver_alias = work / "-native driver"
        driver_alias.symlink_to(driver)
        executable(work / "local compiler", 'exec "$TILLY_TEST_CC" "$@"\n')
        env = dict(os.environ, CC="./local compiler", TILLY_TEST_CC=compiler)
        real_output = work / "output directory"
        real_output.mkdir()
        (work / "output alias").symlink_to(real_output, target_is_directory=True)
        output = real_output / "-adler32 helper"
        output.write_bytes(b"old helper")
        result = precompile(work, "./-native driver", "output alias/-adler32 helper", env=env)
        assert result.returncode == 0, result
        assert result.stdout == os.fsencode(output.resolve()) + b"\n", result
        assert not list(real_output.glob(".tilly-kernel-*"))
        check_helper(output)
        check_partial_failures(build, real_output, driver, output)
        check_paths_and_descriptors(build, work, driver)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(strict=True))
