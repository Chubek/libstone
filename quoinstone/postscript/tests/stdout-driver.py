"""Verify the stack driver preserves raw PostScript stdout, including BOS."""

import struct
import subprocess
import sys


def check(source, stdout=b"", stderr=b"", status=0):
    p = subprocess.run([sys.argv[1]], input=source, capture_output=True)
    assert (p.returncode, p.stdout, p.stderr) == (status, stdout, stderr), (source, p)


def error(source, name, prefix=b""):
    offset = source.rfind(b" ") + 1
    check(source, prefix, name + f" at byte {offset}\n".encode(), 1)


check(br"(a\000\377) print flush", b"a\0\xff")
check(b"(output:) print false 42", b"output:false 42\n")
check(b"() print", b"\n")
check(b"(%stdout) (w) file dup -1 write dup (ok) writestring dup flushfile closefile", b"\xffok")
check(b"(%stdout) (w) file /ASCIIHexEncode filter dup (Hi) writestring dup flushfile closefile",
      b"4869>")
error(b"(prefix) print unknown", b"undefined", b"prefix")
error(b"print", b"stackunderflow")
error(b"3 print", b"typecheck")
error(b"(secret) noaccess print", b"invalidaccess")
error(b"(%stdout) (r) file", b"invalidfileaccess")
error(b"(%stdout) (a) file", b"invalidfileaccess")
error(b"(host-file) (w) file", b"invalidfileaccess")
error(b"(%stdout) /w file", b"typecheck")
error(b"(w) file", b"stackunderflow")
error(b"(%stdout) noaccess (w) file", b"invalidaccess")
error(b"(%stdout) (w) file 1.0 write", b"typecheck")
error(b"0 setobjectformat printobject", b"undefined")
error(b"printobject", b"stackunderflow")
error(b"false 1.0 printobject", b"typecheck")
error(b"false -1 printobject", b"rangecheck")
error(b"false 256 printobject", b"rangecheck")
error(b"1 dict 0 printobject", b"typecheck")
error(b"(secret) noaccess 0 printobject", b"invalidaccess")
error(b"1 array dup dup 0 exch put 0 printobject", b"limitcheck")

for fmt in range(1, 5):
    endian = ">" if fmt % 2 else "<"
    header = struct.pack(endian + "BBH", 127 + fmt, 1, 39)
    root = struct.pack(endian + "BBHI", 9, 249, 3, 8)
    name = struct.pack(endian + "BBHI", 3, 0, 3, 32)
    boolean = struct.pack(endian + "BBHI", 4, 0, 0, 0)
    real = struct.pack(endian + "BBH", 2, 0, 0) + struct.pack(
        (endian if fmt < 3 else "=") + "f", 1.5
    )
    bos = header + root + name + boolean + real + b"add"
    setfmt = f"{fmt} setobjectformat ".encode()
    operands = b"[/add false 1.5] 249 "
    check(setfmt + operands + b"printobject", bos)
    check(setfmt + b"(%stdout) (w) file " + operands + b"writeobject", bos)
    # The root tag must be zero when submitting a BOS as executable input.
    check((bos[:5] + b"\0" + bos[6:]) + b" pop 42", b"42\n")
