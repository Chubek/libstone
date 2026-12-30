"""Drive the generated shell through a real POSIX pseudo-terminal."""
import errno
import fcntl
import os
import pty
import re
import select
import struct
import subprocess
import sys
import termios
import time
master, slave = pty.openpty()
fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 100, 0, 0))
original_attrs = termios.tcgetattr(slave)
env = dict(os.environ, TERM="xterm-256color")
proc = subprocess.Popen([sys.argv[1], "--no-history"], stdin=slave, stdout=slave, stderr=slave, env=env)
# Minimal screen oracle for App's CSI H/J/K/m renderer (ASCII test fixture).
screen = [[" "]*100 for _ in range(24)]
row = col = 0
pending = bytearray()
wire = bytearray()
def feed(data):
    global row, col
    wire.extend(data)
    pending.extend(data)
    while pending:
        if pending[0] == 27:
            match = re.match(rb"\x1b\[([0-9;?]*)([A-Za-z])", pending)
            if not match:
                if len(pending) < 30:
                    return
                del pending[0]
                continue
            args, command = match.groups()
            del pending[:match.end()]
            if command == b"H":
                r,c = (args or b"1;1").split(b";")
                row,col = int(r)-1,int(c)-1
            elif command == b"J":
                for line in screen: line[:] = [" "]*100
            elif command == b"K" and 0 <= row < 24:
                screen[row][:] = [" "]*100
        else:
            ch = pending.pop(0)
            if 32 <= ch < 127 and 0 <= row < 24 and 0 <= col < 100:
                screen[row][col] = chr(ch)
                col += 1
def snapshot():
    return "\n".join("".join(line).rstrip() for line in screen)
def wait_for(predicate, timeout=7):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if select.select([master], [], [], 0.1)[0]:
            try:
                feed(os.read(master, 65536))
            except OSError as e:
                if e.errno == errno.EIO:
                    break
                raise
        if predicate(snapshot()):
            return snapshot()
    raise AssertionError(snapshot())
def send(data):
    os.write(master, data)
try:
    wait_for(lambda s: "F1 Config" in s)
    assert b"\x1b[?2004h" in wire
    send(b"\x1bOP")  # F1
    wait_for(lambda s: "REPLGen settings" in s)
    send(b"\x1b") # standalone Escape
    wait_for(lambda s: "F1 Config" in s)
    send(b"\x1b[15~") # F5: new tab
    wait_for(lambda s: "2:2" in s)
    # Tab 1 occupies columns 1..5. Click it, then create a split there.
    send(b"\x1b[<0;2;1M\x1b[<0;2;1m")
    send(b"\x1bOQ") # F2
    wait_for(lambda s: s.count("lazuli>") >= 2)
    send(b"\x1b[200~value = 77\nvalue\x1b[201~")
    pasted = wait_for(lambda s: "value = 77" in s)
    assert "lazuli> value" not in pasted and "[running" not in pasted, pasted
    send(b"\r")
    wait_for(lambda s: any(line.strip()=="77" for line in s.splitlines()))
    if "--ilazuli" in sys.argv[2:]:
        send(b"@:ruby-v\t")
        wait_for(lambda s: "@:ruby-version" in s)
        send(b"\r\r")
        wait_for(lambda s: "compatibility target" in s)
        send(b"require('jso\t")
        wait_for(lambda s: "json" in s)
        send(b"\r')\r")
        wait_for(lambda s: any(line.strip()=="true" for line in s.splitlines()))
        send(b"@:locals\r")
        wait_for(lambda s: any(line.strip()=="value = 77" for line in s.splitlines()))
    send(b"@:quit\r")
    proc.wait(timeout=5)
    assert proc.returncode == 0
    assert termios.tcgetattr(slave) == original_attrs
    print("PTY: atomic multiline paste, Escape, settings, tab/split keys, mouse and terminal restoration passed")
finally:
    if proc.poll() is None:
        proc.terminate()
        proc.wait(timeout=5)
    os.close(master)
    os.close(slave)
