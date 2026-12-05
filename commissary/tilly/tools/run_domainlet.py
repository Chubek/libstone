#!/usr/bin/env python3
"""Run the first Tilly Domainlet profile in a fail-closed Linux sandbox."""
import argparse
import os
from pathlib import Path
import re
import resource
import subprocess
import sys
import tempfile


MAX_FILE = 64 * 1024
MAX_RESULT = 4096
MAX_REPLY = MAX_RESULT + 1  # Non-nil replies have a final newline.
MAX_DIAGNOSTIC = 2048
SANDBOX_TIMEOUT = 6
KERNEL_HEADER = "mulib-adler32.h"
SELECTOR = r"^mulib-([a-z0-9][a-z0-9-]*)[.]h$"
EXTRACT = (r'(?:"adler32"|"'
           + re.escape(SELECTOR) + r'"\s*,\s*match\[1\])')
HEADER = re.compile(
    r'''\A[ \t\r\n]*'''
    r'''%\{\s*LuaEngine\s*=\s*CCAMR\s*,\s*Fallback\s*=\s*failure\s*\}\s*'''
    r'''%\{\s*Sandbox\s*=\s*BubbleWrap\s*,\s*Fallback\s*=\s*Mote\s*\}\s*'''
    r'''G:Declare\s*\(\s*(?P<name>[A-Za-z_][A-Za-z_0-9]*)\s*,\s*'''
    r'''type\s*:\s*Domainlet\s*,\s*specs\s*:\s*Lua\s*,\s*sandbox\s*:\s*true\s*\)\s*\{\s*'''
    r'''\{!engine\s*:\s*Amalgam8\s*\}\s*\{!repo\s*:\s*Millstone\s*\}\s*'''
    r'''\{!prepare\s*:\s*Extract\s*\(\s*''' + EXTRACT + r'''\s*\)\s*\}[ \t]*\r?\n'''
)
CLOSE = re.compile(r'''(?:\r?\n)[ \t]*\}[ \t\r\n]*\Z''')


class DomainletError(ValueError):
    pass


def parse(source):
    if len(source) > MAX_FILE:
        raise DomainletError("Domainlet exceeds 64 KiB")
    try:
        text = source.decode("utf-8")
    except UnicodeDecodeError as error:
        raise DomainletError("Domainlet must be UTF-8") from error
    if "\0" in text:
        raise DomainletError("NUL is not allowed in a Domainlet source file")
    header, close = HEADER.match(text), CLOSE.search(text)
    if not header:
        raise DomainletError("unsupported Domainlet preamble or kernel selection; expected "
                             "CCAMR/failure, BubbleWrap/Mote, Amalgam8, Millstone, "
                             "and an allowlisted Adler-32 Extract")
    if not close or close.start() < header.end() or not text[header.end():close.start()].strip():
        raise DomainletError("expected Lua body followed by the closing declaration brace")
    matched = re.fullmatch(SELECTOR, KERNEL_HEADER)
    if matched is None or matched[1] != "adler32":
        raise DomainletError("the fixed kernel does not match the Extract allowlist")
    return header["name"], text[header.end():close.start()].encode("utf-8") + b"\n"


def local_executable(path):
    if not path.is_absolute():
        raise DomainletError("worker and precompiled kernel paths must be absolute")
    resolved = path.resolve(strict=True)
    if not resolved.is_file() or not os.access(resolved, os.X_OK):
        raise DomainletError(f"not an executable regular file: {resolved}")
    return resolved


def sandbox_argv(worker, kernel):
    bwrap = next((p for p in ("/usr/bin/bwrap", "/bin/bwrap")
                  if Path(p).is_file() and os.access(p, os.X_OK)), None)
    if bwrap is None:
        raise DomainletError("BubbleWrap is unavailable; Mote fallback is not implemented")
    return [bwrap, "--unshare-all", "--unshare-user", "--disable-userns", "--die-with-parent",
            "--new-session", "--cap-drop", "ALL", "--clearenv", "--chdir", "/",
            "--ro-bind", str(worker), "/domainlet-worker",
            "--ro-bind", str(kernel), "/domainlet-kernel",
            "--remount-ro", "/", "--", "/domainlet-worker", "/domainlet-kernel"]


def set_limits():
    for kind, ceiling in (
        (resource.RLIMIT_CORE, 0),
        (resource.RLIMIT_AS, 256 * 1024 * 1024),
        (resource.RLIMIT_FSIZE, 1024 * 1024),
        (resource.RLIMIT_CPU, 4),
        (resource.RLIMIT_NOFILE, 64),
    ):
        # An inherited limit can be stricter than the pilot's ceiling.
        bounded = tuple(ceiling if limit == resource.RLIM_INFINITY else min(limit, ceiling)
                        for limit in resource.getrlimit(kind))
        resource.setrlimit(kind, bounded)


def run_sandboxed(worker, kernel, lua):
    argv = sandbox_argv(worker, kernel)
    with tempfile.TemporaryFile() as inp, tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        inp.write(lua)
        inp.seek(0)
        try:
            proc = subprocess.run(argv, stdin=inp, stdout=out, stderr=err, timeout=SANDBOX_TIMEOUT,
                                  env={}, close_fds=True, preexec_fn=set_limits)
        except subprocess.TimeoutExpired as error:
            raise DomainletError("sandbox timed out; no unsandboxed fallback") from error
        except (OSError, subprocess.SubprocessError) as error:
            raise DomainletError(f"cannot launch sandbox; no unsandboxed fallback: {error}") from error
        if proc.returncode != 0:
            err.seek(0)
            diagnostic = err.read(MAX_DIAGNOSTIC).decode("utf-8", errors="replace").strip()
            # Worker diagnostics can contain source text. Keep them on one safe line.
            detail = ascii(diagnostic) if diagnostic else f"exit status {proc.returncode}"
            raise DomainletError("sandbox or Domainlet failed; no unsandboxed fallback "
                                 f"(Mote is not implemented): {detail}")
        out.seek(0)
        reply = out.read(MAX_REPLY + 1)
        if len(reply) > MAX_REPLY:
            raise DomainletError(f"Domainlet result exceeds {MAX_RESULT} bytes")
        if reply and not reply.endswith(b"\n"):
            raise DomainletError("malformed Domainlet result: missing final newline")
        return reply


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--worker", type=Path, required=True, help="trusted static CCAMR worker")
    parser.add_argument("--kernel", type=Path, required=True, help="precompiled static adler32 helper")
    parser.add_argument("program", type=Path)
    args = parser.parse_args()
    try:
        with args.program.open("rb") as fp:
            _, lua = parse(fp.read(MAX_FILE + 1))
        reply = run_sandboxed(local_executable(args.worker), local_executable(args.kernel), lua)
        sys.stdout.buffer.write(reply)
    except (OSError, RuntimeError, subprocess.SubprocessError, DomainletError) as error:
        print(f"tilly domainlet: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
