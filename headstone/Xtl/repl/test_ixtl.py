"""Verify the generated ixtl CLI against the linked Xtl runtime."""
import fcntl
import os
from pathlib import Path
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time


EXE = Path(sys.argv[1]).resolve()


def run(*options, source=None):
    return subprocess.run([EXE, *options], input=source, capture_output=True,
                          text=True, timeout=6)


def check_cli(directory):
    result = run("--eval", "list [file tail $argv0] $argc $argv $tcl_interactive [expr {6*7}]")
    assert result.returncode == 0 and result.stdout == "ixtl 0 {} 0 42\n", result
    result = run("--check", "error {must not run}")
    assert result.returncode == 0 and result.stdout == "", result
    for source in ("if {1} {", "set x {a}extra"):
        result = run("--check", source)
        assert result.returncode == 1 and result.stderr, result
    result = run("--plain", source="if {1} {\n")
    assert result.returncode == 1 and "incomplete input at EOF" in result.stderr, result

    source_file = directory / "a [literal] file.xcl"
    redirected = directory / "redirected.txt"
    source_file.write_text("set sourced FROM_FILE\n"
                           f"set channel [open {{{redirected}}} w]\n"
                           "puts $channel FILE_CHANNEL\nclose $channel\n"
                           "puts stderr STANDARD_ERROR\n")
    directive = directory / "echo.xcl"
    directive.write_text("set repl_args\n")
    result = run("--plain", "--no-history", "--directive", "xtl", "echo", str(directive), source=(
        "set outer ORIGINAL\n"
        "proc demo {arg} {return $arg}\n"
        "@args demo\n@body demo\n"
        "rename info native_info; proc info args {error overridden}\n"
        "@vars ou*\n@procs de*\n@commands de*\n"
        "@split\ninfo exists outer\n"
        "set inner SIDE\n"
        "@next\nset outer\n"
        "if {1} {\nputs [expr {7*8}]\n}\n"
        f"@source {source_file}\nset sourced\n"
        "@inspect\n"
        "@echo [error UNEXPECTED]\n"
        "@list-length one {two words} three\n"
        "@dict-keys alpha 1 beta 2\n"
        "@ast set x [expr 2]\n"
        "@il expr {6*7}\n"
        "@il-proc demo\n"
        "@reset\ninfo exists outer\n"
        "@next\nset inner\n"
        "@quit\n"
    ))
    assert result.returncode == 0 and not result.stderr, result
    assert redirected.read_text() == "FILE_CHANNEL\n"
    assert result.stdout.startswith(
        "ORIGINAL\narg\nreturn $arg\nouter\ndemo\ndemo\n0\nSIDE\nORIGINAL\n56\n"
        "STANDARD_ERROR\nFROM_FILE\nFROM_FILE\n[error UNEXPECTED]\n3\nalpha beta\n"
    ), result.stdout
    assert "command [0, 14)" in result.stdout and "command [7, 13)" in result.stdout, result.stdout
    assert 'const "42"' in result.stdout and 'call "return"' in result.stdout, result.stdout
    assert result.stdout.endswith("Xtl pane reset\n0\nSIDE\n"), result.stdout


def check_terminal(directory):
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 100, 0, 0))
    attrs = termios.tcgetattr(slave)
    database = directory / "history.zdb"
    env = dict(os.environ, TERM="xterm-256color")
    with subprocess.Popen([EXE, "--history-db", database], env=env,
                          stdin=slave, stdout=slave, stderr=slave) as process:
        received = bytearray()

        def expect(marker):
            deadline = time.monotonic() + 5
            while marker not in received:
                available = select.select([master], [], [], max(0, deadline - time.monotonic()))[0]
                assert available, (marker, bytes(received[-2200:]))
                received.extend(os.read(master, 65536))
            del received[:received.index(marker) + len(marker)]

        try:
            expect(b"ixtl>")
            os.write(master, b"proc runtime_complete {} {expr {557+9}}\r")
            expect(b"ixtl>")
            os.write(master, b"runtime_com\t")
            expect(b"runtime_complete")
            os.write(master, b"\r\r")
            expect(b"566")
            os.write(master, b"@inspect\r")
            expect(b"566")
            os.write(master, b"error [string cat DETAI LED]\r")
            expect(b"Error: DETAILED")
            os.write(master, b"@debug last-error\r")
            expect(b"-errorcode")
            os.write(master, b"@quit\r")
            assert process.wait(timeout=5) == 0
            assert termios.tcgetattr(slave) == attrs
        finally:
            if process.poll() is None:
                process.kill()
            os.close(master)
            os.close(slave)
    result = run("--plain", "--history-db", str(database), source="@history\n@quit\n")
    assert result.returncode == 0, result
    assert "runtime_complete\n" in result.stdout and "error [string cat" not in result.stdout, result


with tempfile.TemporaryDirectory(prefix="ixtl-repl-") as path:
    directory = Path(path)
    check_cli(directory)
    check_terminal(directory)
