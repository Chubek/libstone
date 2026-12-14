#!/usr/bin/env python3
"""Exercise the TTyPack shell and local IPC using only the Python stdlib."""

import errno
import fcntl
import os
from pathlib import Path
import pty
import select
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import termios
import time


EXE = str(Path(sys.argv[1]).resolve())


def run(env, *args, **kwargs):
    return subprocess.run([EXE, *args], env=env, capture_output=True, timeout=8, **kwargs)


def wait_socket(path, process):
    limit = time.monotonic() + 8
    while not path.is_socket():
        if process.poll() is not None:
            raise AssertionError(process.communicate())
        assert time.monotonic() < limit, f"server never created {path}"
        time.sleep(0.01)


def check_ipc(env, directory):
    endpoint = directory / "shell.sock"
    endpoint.write_text("existing")
    assert run(env, "--serve", str(endpoint)).returncode != 0
    assert endpoint.read_text() == "existing"
    endpoint.unlink()
    directory.chmod(0o755)
    assert run(env, "--serve", str(endpoint)).returncode != 0
    directory.chmod(0o700)

    with subprocess.Popen([EXE, "--serve", str(endpoint)], env=env, stderr=subprocess.PIPE) as server:
        try:
            wait_socket(endpoint, server)
            assert endpoint.stat().st_mode & 0o777 == 0o600
            send = lambda script: run(env, "--send", str(endpoint), script)
            first = send("@greet {Tcl world}; puts stderr logged; set config_order")
            assert first.returncode == 0, first.stderr
            assert first.stdout == b"hello Tcl world\nlogged\nextension config\n", first.stdout
            assert send("set tcl_interactive").stdout == b"0\n"
            help_output = send("@help").stdout
            for name in ("follow", "history", "panel"):
                assert ("@" + name).encode() in help_output
                assert send(f"::xtlsh::directive {name} list").returncode == 1
            assert send("llength [@history]").stdout == b"0\n"
            assert send("@history -1").returncode == 1
            assert send("@panel invalid").returncode == 1
            assert send("@follow extra").returncode == 1
            assert send("set {literal} {a; b [c]}").stdout == b"a; b [c]\n"
            assert send("set literal").stdout == b"a; b [c]\n"
            assert send("set p [list puts fixed]; ::xtlsh::directive p $p; @p").stdout == b"fixed\n"
            assert send("proc swap {} {::xtlsh::directive swap [list puts replacement]}; "
                        "::xtlsh::directive swap swap; @swap; @swap").stdout == b"replacement\n"
            assert send("puts -nonewline partial; expr 2+3").stdout == b"partial\n5\n"
            failed = send("error marker")
            assert failed.returncode == 1 and failed.stderr == b"marker\n", failed
            with socket.socket(socket.AF_UNIX) as stalled:
                stalled.connect(str(endpoint))
                stalled.sendall(b"\0\0")
                assert send("expr 21*2").stdout == b"42\n"
            with socket.socket(socket.AF_UNIX) as oversized:
                oversized.settimeout(3)
                oversized.connect(str(endpoint))
                oversized.sendall(struct.pack("!I", 256 * 1024 + 1))
                assert oversized.recv(1) == b""
            assert send("after 25 {set idle_value READY}; set waiting 1").stdout == b"1\n"
            limit = time.monotonic() + 3
            while send("info exists idle_value").stdout != b"1\n":
                assert time.monotonic() < limit
            assert send("set idle_value").stdout == b"READY\n"
            assert send("@quit").returncode == 0
            assert server.wait(timeout=5) == 0, server.stderr.read().decode(errors="replace")
            assert not endpoint.exists()
        finally:
            if server.poll() is None:
                server.terminate()


class Terminal:
    def __init__(self, env, *args, width=100, height=28):
        self.master, self.slave = pty.openpty()
        fcntl.ioctl(self.slave, termios.TIOCSWINSZ, struct.pack("HHHH", height, width, 0, 0))
        self.before = termios.tcgetattr(self.slave)
        self.process = subprocess.Popen(
            [EXE, *args], env=env, stdin=self.slave, stdout=self.slave, stderr=self.slave
        )
        self.capture = bytearray()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        if self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=3)
        os.close(self.master)
        os.close(self.slave)

    def send(self, keys):
        os.write(self.master, keys)

    def expect(self, marker, timeout=6):
        deadline = time.monotonic() + timeout
        while marker not in self.capture:
            remaining = deadline - time.monotonic()
            assert remaining > 0 and select.select([self.master], [], [], remaining)[0], (
                marker, bytes(self.capture[-2600:]), self.process.poll()
            )
            try:
                self.capture.extend(os.read(self.master, 65536))
            except OSError as exc:
                if exc.errno == errno.EIO:
                    raise AssertionError((marker, self.capture[-1500:])) from exc
                raise
        end = self.capture.index(marker) + len(marker)
        del self.capture[:end]

    def check_restored(self, code=0):
        assert self.process.wait(timeout=4) == code
        assert termios.tcgetattr(self.slave) == self.before


def check_terminal(env, directory):
    endpoint = directory / "terminal.sock"
    with Terminal(env, "--listen", str(endpoint)) as terminal:
        terminal.expect(b"\x1b[?1049h")
        terminal.expect(b"Configured_panel")
        terminal.expect(b"Pane 1 / Output")
        terminal.send(b"pu\t")
        terminal.expect(b"puts")
        terminal.send(b" [expr {20 * 3}]\r")
        terminal.expect(b"60")

        terminal.send(b"if {1} {")
        terminal.expect(b"\x1b[4m")
        terminal.send(b"\r")
        terminal.expect(b"\x1b[7m ")
        terminal.send(b"puts [expr {8*9}]\r}\r")
        terminal.expect(b"72")

        history = run(env, "--send", str(endpoint),
                      'set entries [@history 1]; set lines [split [lindex $entries 0] "\\n"]; '
                      'list [llength $entries] [llength $lines] [string trim [lindex $lines 1]]')
        assert history.stdout == b"1 3 {puts [expr {8*9}]}\n", history
        panel = run(env, "--send", str(endpoint), "@panel hide; @panel show; @follow")
        assert panel.returncode == 0, panel.stderr

        terminal.send(b"set first_pane value\r")
        terminal.expect(b"value")
        terminal.send(b"\x1bOQ")  # F2: split
        terminal.expect(b"* Pane 2 / Output")
        terminal.send(b"info exists first_pane\r")
        terminal.expect(b"H\x1b[0m0")
        with socket.socket(socket.AF_UNIX) as stalled:
            stalled.connect(str(endpoint))
            stalled.sendall(b"\0\0")
            remote = run(env, "--send", str(endpoint), "set pane_from_ipc [expr {900+79}]")
            assert remote.stdout == b"979\n", remote
            terminal.expect(b"[IPC]")
            terminal.expect(b"H\x1b[0m979")
            terminal.send(b"puts [expr {$pane_from_ipc + 10}]\r")
            terminal.expect(b"H\x1b[0m989")
        terminal.send(b"\x1b[13~")  # F3: focus Pane 1
        terminal.expect(b"* Pane 1 / Output")

        terminal.send(b"@tab second\r")
        terminal.expect(b"[ second | main ]")
        terminal.send(b"@greet {PTY check}\r")
        terminal.expect(b"hello PTY check")
        terminal.send(b"after 30 {puts [string repeat z 9]}\r")
        terminal.expect(b"[Tcl events]")
        terminal.expect(b"zzzzzzzzz")

        terminal.send(b"\x1b[20")
        terminal.send(b"0~set paste_value [expr {78+91}]\r\nputs $paste_value\x1b[201~")
        terminal.expect(b"paste_value")
        absent = select.select([terminal.master], [], [], 0.1)[0]
        if absent:
            terminal.capture.extend(os.read(terminal.master, 65536))
        assert b"H\x1b[0m169" not in terminal.capture
        terminal.send(b"\r")
        terminal.expect(b"H\x1b[0m169")

        terminal.send(b"set demo_variable [expr {300+47}]; list\r")
        terminal.expect(b"% set demo_variable")
        terminal.send(b'puts "$demo_\t"\r')
        terminal.expect(b"H\x1b[0m347")

        terminal.send(b"\x04")  # Ctrl+D, empty input
        terminal.expect(b"\x1b[?1049l")
        terminal.expect(b"\x1b[?25h")
        terminal.check_restored()
    assert not endpoint.exists()

    with Terminal(env, "-B") as terminal:
        terminal.expect(b"% ")
        terminal.send(b"puts $tcl_interactive\n")
        terminal.expect(b"\r\n1\r\n")
        terminal.send(b"\x04")
        terminal.check_restored()

    with Terminal(env, "--no-config") as terminal:
        terminal.expect(b"Pane 1 / Output")
        terminal.send(b"proc complete_me {} {return MARKER}\rcomplete_m\t\r")
        terminal.expect(b"H\x1b[0mMARKER")
        terminal.send(b"@quit\r")
        terminal.expect(b"\x1b[?1049l")
        terminal.check_restored()

    with Terminal(env, "--no-config") as terminal:
        terminal.expect(b"Pane 1 / Output")
        terminal.process.send_signal(signal.SIGTERM)
        terminal.expect(b"\x1b[?1049l")
        terminal.check_restored(128 + signal.SIGTERM)


def main():
    with tempfile.TemporaryDirectory(prefix="xtl-tty-") as scratch:
        root = Path(scratch)
        config = root / "xtlsh"
        (config / "extensions").mkdir(parents=True)
        (config / "themes").mkdir()
        (config / "extensions" / "example.xcl").write_text(
            "set config_order extension\n"
            "proc greet {value} {puts \"hello $value\"}\n"
            "::xtlsh::directive greet greet\n"
        )
        (config / "Config.xcl").write_text(
            "lappend config_order config\n"
            "::xtlsh::indent 4\n"
            "::xtlsh::theme tests\n"
            "::xtlsh::panel Configured_panel {Configured content}\n"
        )
        (config / "themes" / "tests.conf").write_text('roles.command.fg = "#40bfff"\n')
        env = dict(os.environ, XDG_CONFIG_HOME=scratch, HOME=scratch, TERM="xterm-256color")
        script = root / "args.xcl"
        script.write_text("puts $tcl_interactive; puts $argv0; puts $argc; puts [lindex $argv 0]; "
                          "puts [info exists config_order]\n")
        result = run(env, str(script), "a b")
        assert result.returncode == 0 and result.stdout == f"0\n{script}\n1\na b\n0\n".encode(), result
        result = run(env, input=b"if {1} {\nputs [expr {20+22}]\n}\n")
        assert result.returncode == 0 and result.stdout == b"42\n", result
        check_ipc(env, root)
        check_terminal(env, root)


if __name__ == "__main__":
    main()
