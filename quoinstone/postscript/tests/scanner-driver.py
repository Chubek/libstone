"""Scanner/driver integration checks; pass the path to the built quoin-ps."""
import subprocess
import sys

cli = sys.argv[1]


def check(source, code, stdout, stderr):
    p = subprocess.run([cli], input=source, text=True, capture_output=True)
    assert (p.returncode, p.stdout, p.stderr) == (code, stdout, stderr), (
        source, p.returncode, p.stdout, p.stderr
    )


check("false%comment\r\n42 dup pop", 0, "false 42\n", "")
check("42(unterminated", 1, "", "syntaxerror at byte 2\n")
check("42 1)", 1, "", "syntaxerror at byte 4\n")
check("42% comment", 0, "42\n", "")
check("42 quit undefined (unterminated", 0, "42\n", "")
print("scanner driver passed")
