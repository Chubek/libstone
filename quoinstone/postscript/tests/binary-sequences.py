"""Exercise PLRM §3.14 via the bundled quoin-ps driver; optionally compare Ghostscript."""

import struct
import subprocess
import sys


driver = [sys.argv[1]]
gs = [sys.argv[2], "-q", "-dNODISPLAY", "-dBATCH", "-"] if len(sys.argv) > 2 else None


def check(source, expected, ghostscript=False):
    p = subprocess.run(driver, input=source, capture_output=True)
    assert (p.returncode, p.stdout, p.stderr) == (0, expected + b"\n", b""), (source[:100], p)
    if gs and ghostscript:
        p = subprocess.run(gs, input=b"1 setobjectformat " + source + b" pstack\n", capture_output=True)
        assert p.returncode == 0 and p.stderr == b"", p
        assert b" ".join(reversed(p.stdout.splitlines())) == expected, p


def error(source, kind, offset=None):
    p = subprocess.run(driver, input=source, capture_output=True)
    assert p.returncode == 1 and p.stdout == b"", p
    expected = kind + b" at byte "
    if offset is not None:
        assert p.stderr == expected + str(offset).encode() + b"\n", p
    else:
        assert p.stderr.startswith(expected), p


def record(kind, length=0, value=0, endian=">", tag=0):
    return struct.pack(endian + "BBH", kind, tag, length) + (
        value if isinstance(value, bytes) else struct.pack(endian + "I", value & 0xFFFFFFFF)
    )


def sequence(count, records, data=b"", code=128, extended=False):
    endian = "<" if code % 2 else ">"
    payload = b"".join(records) + data
    if extended or not count or count > 255 or len(payload) + 4 > 65535:
        header = struct.pack(endian + "BBHI", code, 0, count, 8 + len(payload))
    else:
        header = struct.pack(endian + "BBH", code, count, 4 + len(payload))
    return header + payload


def hexstring(data):
    return b"<" + data.hex().encode() + b">"


sample = sequence(1, [record(1, value=42)])
check(b"10" + sample + b"add", b"52", ghostscript=True)
check(b"{" + sample + b"} exec", b"{42}", ghostscript=True)
check(hexstring(sample) + b" token", b"() {42} true", ghostscript=True)
check(hexstring(sample + b" 9") + b" token pop exec exch length", b"42 2", ghostscript=True)
check(hexstring(sample) + b" cvx exec", b"42", ghostscript=True)
check(hexstring(sample) + b" executeonly cvx exec", b"42")
file_input = b"(" + sample.hex().encode() + b">) /ASCIIHexDecode filter"
check(file_input + b" cvx exec", b"42", ghostscript=True)
check(file_input + b" executeonly cvx exec", b"42")
check(file_input + b" token pop exec", b"42", ghostscript=True)
check(b"true setpacking { " + sample + b" } exec type", b"arraytype")

for code in range(128, 132):
    endian = "<" if code % 2 else ">"
    floating = struct.pack("=f" if code >= 130 else endian + "f", -1.5)
    items = [
        record(1, value=-300, endian=endian),
        record(2, value=floating, endian=endian),
        record(2, 4, -12, endian),
        record(4, value=0, endian=endian),
        record(128, endian=endian),
        record(138, endian=endian),
    ]
    program = sequence(6, items, code=code, extended=bool(code % 2))
    check(program + b" xcheck exch xcheck", b"-300 -1.5 -0.75 false true true")

check(sequence(0, [], extended=True) + b" 9", b"9")
check(sequence(257, [record(0)] * 257) + b" count", b" ".join([b"null"] * 257 + [b"257"]))
long_string = b"x" * 65535
program = sequence(1, [record(5, len(long_string), 8)], long_string)
check(program + b" length", b"65535")

# Binary input is fully scanned before execution; the immediate name sees the
# definition before the sequence, including false as a real lookup result.
definitions = [
    record(3, 5, 40),
    record(1, value=1),
    record(131, 65535, 51),  # def
    record(6, 5, 40),
    record(131, 5, 40),
]
check(b"/probe false def " + sequence(5, definitions, b"probe"), b"false 1", ghostscript=True)
check(sequence(1, [record(3, 65535, 480)]), b"/DeviceN", ghostscript=True)
check(b"2 3 \x92\x01 \x91\x01", b"5 /add", ghostscript=True)
check(b"\x8a\x3f\xc0\x00\x00\x8b\x00\x00\xc0\x3f" + b"\x8c" + struct.pack("=f", 1.5),
      b"1.5 1.5 1.5", ghostscript=True)
check(b"\x95\xa1\x02\x00\xfd\xff\x03\x00 aload pop", b"-1.5 1.5", ghostscript=True)
check(b"\x95\xb0\x02\x00" + struct.pack("<ff", 1.25, -2.0) + b" aload pop", b"1.25 -2.0")
for representation, count_bytes in ((49, b"\x00\x02"), (177, b"\x02\x00")):
    check(bytes((149, representation)) + count_bytes + struct.pack("=ff", 1.25, -2.0)
          + b" aload pop", b"1.25 -2.0")

# Overlapping string and array views preserve shared storage, recursively
# referenced arrays are usable, and nested arrays remain deferred.
overlap = sequence(2, [record(5, 2, 16), record(5, 2, 17)], b"abc")
check(overlap + b" exch dup 1 88 put pop", b"(Xc)")
aliases = sequence(2, [record(9, 2, 16), record(9, 1, 24), record(1, value=5), record(4)])
check(aliases + b" exch 1 8 put 0 get", b"8")
recursive = sequence(1, [record(9, 1, 0)])
check(recursive + b" dup 0 get eq", b"true", ghostscript=True)
nested = sequence(1, [record(137, 1, 8), record(1, value=8)])
check(nested + b" xcheck", b"true", ghostscript=True)
check(nested + b" exec", b"8", ghostscript=True)
executable_string = sequence(1, [record(133, 3, 8)], b"1 2")
check(executable_string, b"1 2", ghostscript=True)
check(b"true setglobal /g 2 array def " + aliases
      + b" g 0 3 -1 roll put g 1 3 -1 roll put g length", b"2", ghostscript=True)
check(b"currentobjectformat 0 setobjectformat /\x80 length 1 setobjectformat " + sample,
      b"1 1 42")
check(b"2 setobjectformat save 0 setobjectformat currentobjectformat exch restore "
      b"currentobjectformat " + sample, b"0 2 42", ghostscript=True)
error(b"0 setobjectformat <6784> cvi", b"typecheck")

for malformed in (
    sample[:-1],
    sample[:2] + b"\x00\x04" + sample[4:],
    b"\x81\x00\x01\x00",
    sequence(1, [record(1, tag=1)]),
    sequence(1, [record(1, length=1)]),
    sequence(1, [record(0, value=1)]),
    sequence(1, [record(4, value=2)]),
    sequence(1, [record(7)]),
    sequence(1, [record(2, length=32)]),
    sequence(1, [record(2, value=0x7F800000)]),
    sequence(1, [record(5, 1, 8)]),
    sequence(1, [record(5, 1, 7)]),
    sequence(2, [record(9, 1, 16), record(5, 8, 16)], b"abcdefgh"),
    sequence(1, [record(9, 1, 9), record(0)]),
    b"\x95\x30\x00\x01\x00",
):
    error(b"false " + malformed, b"syntaxerror", 6)
error(sequence(1, [record(3, 65535, 226)]), b"undefined")
error(sequence(1, [record(6, 7, 8)], b"missing"), b"undefined")
error(b"/local [] def true setglobal " + sequence(1, [record(6, 5, 8)], b"local"), b"invalidaccess")
error(b"\x91\xe2", b"undefined")
error(b"0 setobjectformat 0 0 writeobject", b"undefined")

# Exercise the registered writer through a guest filter. Compare byte-for-byte
# with a separately packed expected sequence, including the output-only tag.
for format_id in range(1, 5):
    code = format_id + 127
    endian = "<" if code % 2 else ">"
    floating = struct.pack("=f" if code >= 130 else endian + "f", 1.5)
    expected = sequence(1, [
        record(9, 4, 8, endian, tag=77),
        record(3, 4, 40, endian),
        record(4, 0, 0, endian),
        record(2, 0, floating, endian),
        record(5, 2, 44, endian),
    ], b"namexy", code)
    check(str(format_id).encode() + b" setobjectformat /s " + str(len(expected)).encode()
          + b" string def s /NullEncode filter dup [/name false 1.5 (xy)] 77 writeobject closefile s "
          + hexstring(expected) + b" eq", b"true")

check(b"/s 12 string def s /NullEncode filter dup 42 0 writeobject closefile s token pop exec", b"() 42")
error(b"12 string /NullEncode filter 1 dict 0 writeobject", b"typecheck")
error(b"12 string /NullEncode filter (a) noaccess 0 writeobject", b"invalidaccess")
error(b"12 string /NullEncode filter 1e100 0 writeobject", b"rangecheck")
error(b"12 string /NullEncode filter 1 array dup dup 0 exch put 0 writeobject", b"limitcheck")
print("binary object sequences passed" + (" with Ghostscript comparisons" if gs else ""))
