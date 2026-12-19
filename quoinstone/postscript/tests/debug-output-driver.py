"""Verify debug output and the CLI's separate final stack line."""
import subprocess
import sys


def check(source, stdout, stderr=b"", status=0):
    child = subprocess.run([sys.argv[1]], input=source, capture_output=True)
    assert (child.returncode, child.stdout, child.stderr) == (status, stdout, stderr), child


check(br"(a\000\377) = (a\000\377) ==", b"a\0\xff\n(a\\000\\377)\n")
check(b"/x false stack pstack", b"false\nx\nfalse\n/x\n/x false\n")
check(b"stack pstack", b"\n")
check(b"==", b"", b"stackunderflow at byte 0\n", 1)
check(b"(secret) noaccess 8 stack", b"8\n", b"invalidaccess at byte 20\n", 1)
