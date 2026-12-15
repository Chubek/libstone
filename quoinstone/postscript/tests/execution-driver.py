"""Execution/reader integration checks; pass the path to the built quoin-ps."""
import subprocess
import sys

cli = sys.argv[1]


def check(source, out="", error=""):
    result = subprocess.run([cli], input=source, text=True, capture_output=True)
    expected = (1 if error else 0, "" if error else out + "\n", error)
    actual = (result.returncode, result.stdout, result.stderr)
    assert actual == expected, (source, actual, expected)


check("false { 1 } { 2 } ifelse", "2")
check("true { false } if", "false")
check("true cvx { 11 } if false cvx { 12 } if", "11")
check("false cvx { 1 } { 2 } ifelse", "2")
check("2 cvx { 7 } repeat", "7 7")
check("1 cvx 1 cvx 3 cvx {} for", "1 2 3")
check("-1 cvx {} repeat", error="rangecheck at byte 10\n")
check("/p { 2 3 add } def p", "5")
check("{ { 7 } exec } exec", "7")
check("0 1 4 { dup 2 eq { exit } if } for 8", "0 1 2 8")
check("3 -1 1 {} for", "3 2 1")
check("16#ff 2#101 1.5e1", "255 5 15.0")
check("{ 8#17 } exec", "15")
check("/0x10 17 def 0x10", "17")
check("1e9999", error="limitcheck at byte 0\n")
check("{ 1e9999 }", error="limitcheck at byte 2\n")
check("0 { 99 } repeat 3 { 8 } repeat", "8 8 8")
check("{ 4 exit 5 } loop 6", "4 6")
check("(ab) {} forall", "97 98")
check("{ 1 stop 2 } stopped 3", "1 true 3")
check("{ 1 } stopped", "1 false")
check("4 stop 5", "4")
check("{ pop } stopped", "true")
check("exit", error="invalidexit at byte 0\n")
check("2 { } if", error="typecheck at byte 6\n")
check("-1 {} repeat", error="rangecheck at byte 6\n")
check("{ 1", error="syntaxerror at byte 0\n")
check("42(unterminated", error="syntaxerror at byte 2\n")
check("token", error="undefined at byte 0\n")
check("filter", error="undefined at byte 0\n")
print("execution driver passed")
