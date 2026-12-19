import errno
import fcntl
import os
import pty
import select
import signal
import struct
import subprocess
import sys
import termios
import time


def exercise(command, actions, expected_status, forbidden=()):
    master, slave = pty.openpty()
    before = termios.tcgetattr(slave)
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 100, 0, 0))
    process = subprocess.Popen(
        command, stdin=slave, stdout=slave, stderr=slave,
        env=dict(os.environ, TERM="xterm-256color"),
    )
    transcript = bytearray()

    def wait_for(needle, start=0):
        deadline = time.monotonic() + 3
        while needle not in transcript[start:]:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([master], [], [], remaining)[0]:
                raise AssertionError(f"Missing {needle!r} in {transcript[start:][-3000:]!r}")
            try:
                transcript.extend(os.read(master, 16384))
            except OSError as error:
                if error.errno == errno.EIO:
                    raise AssertionError(f"REPL exited before displaying {needle!r}") from error
                raise

    try:
        wait_for(b"POSTSCRIPT WORKBENCH")
        for action, expected in actions:
            start = len(transcript)
            if isinstance(action, int):
                process.send_signal(action)
            else:
                os.write(master, action)
            wait_for(expected, start)
        wait_for(b"\x1b[?25h")
        assert process.wait(timeout=3) == expected_status
        assert termios.tcgetattr(slave) == before, "terminal attributes were not restored"
        assert b"\x1b[?1049h" in transcript and b"\x1b[?1049l" in transcript
        assert b"\x1b[?2004h" in transcript and b"\x1b[?2004l" in transcript
        assert b"\x1b[?25l" in transcript and b"\x1b[?25h" in transcript
        assert all(sequence not in transcript for sequence in forbidden)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        os.close(master)
        os.close(slave)


exercise([sys.argv[1]], [
    (b"/square {\r", "·".encode()),
    (b"dup mul } def\r9 square\r", b"stack: 81"),
    (b"{!tab:\"alternate\"}\r", b"Opened tab alternate"),
    (b"\x1bOQ", b"stack: 81"),
    (b"\x1b[200~\n10 20 add\n\x1b[201~", b"10"),
    (b"\r", b"stack: 81 30"),
    (b"(proof\\033]999\\007\\000\\377) print\r", b"stdout: proof\\x1b]999\\x07\\x00\\xff"),
    (b"\x11", b"\x1b[?1049l"),
], 0, forbidden=(b"\x1b]999", b"\x07", b"\x00", b"\xff"))

exercise([sys.argv[2], "--interactive"], [
    (b"showpage\r", b"38;2;23;181;84;48;2;23;181;84m" + "▀".encode()),
    (signal.SIGTERM, b"\x1b[?1049l"),
], 128 + signal.SIGTERM)
