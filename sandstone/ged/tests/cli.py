import subprocess
import sys
import tempfile
from pathlib import Path

ged = sys.argv[1]


def invoke(*a, ok=True, data=None):
    p = subprocess.run([ged, *a], input=data, capture_output=True)
    assert (p.returncode == 0) == ok, (a, p.returncode, p.stdout, p.stderr)
    return p


def run(*a, **kwargs):
    return invoke(*a, **kwargs).stdout.decode().strip()


def fails(*a, error, data=None, output=b""):
    p = invoke(*a, ok=False, data=data)
    assert p.stdout.splitlines() == output.splitlines(), (a, p.stdout)
    assert error in p.stderr, (a, p.stderr)
    return p


for flag in ("-h", "--help"):
    p = invoke(flag)
    assert b"stream PROFILE FILE|- [OFFSET]" in p.stdout and not p.stderr
assert "rv64-mini" in run("references").splitlines()
for arguments in (
    ("references", "extra"),
    ("inspect", "ref:wasm-mini", "extra"),
    ("forms", "ref:wasm-mini", "extra"),
    ("decode", "ref:wasm-mini", "4103", "extra"),
    ("reencode", "ref:wasm-mini", "4103", "exact", "extra"),
    ("stream", "ref:wasm-mini", "-", "0", "extra"),
):
    fails(*arguments, error=b"unexpected argument: extra", data=b"\x41\x03")
fails("bad-command", "missing.edir", error=b"unknown command: bad-command")
fails("--cache", "-1", "references", error=b"invalid cache entry count")

assert run("encode", "ref:rv64-mini", "rv64.add", "1", "2", "3") == "b3003100"
assert run("encode", "ref:wasm-mini", "wasm.i32.const", "-0X2") == "417e"
assert run("--byte-table", "decode", "ref:wasm-mini", "418300") == "wasm.i32.const 3 [3]"
assert run("reencode", "ref:wasm-mini", "418300", "canonical") == "4103"
assert run("reencode", "ref:wasm-mini", "418300", "exact") == "418300"
assert run("relocate", "ref:rv64-mini", "rv64.beq", "0x1000", "1", "2", "@loop", "--", "loop=0x1008") == "63842000"
run("relocate", "ref:rv64-mini", "rv64.beq", "0x1000", "1", "2", "@loop", "--", ok=False)
fails("relocate", "ref:rv64-mini", "rv64.beq", "-1", "1", "2", "@loop", "--",
      "loop=8", error=b"invalid instruction address")
fails("relocate", "ref:rv64-mini", "rv64.beq", "0", "1", "2", "@loop", "--",
      "loop=-1", error=b"invalid symbol address")
fails("reencode", "ref:wasm-mini", "41034104", "exact", error=b"not a standalone instruction")
p = fails("reencode", "ref:wasm-mini", "4180", "exact", error=b"need_more:")
assert b"COMMAND" not in p.stderr

with tempfile.TemporaryDirectory() as d:
    p = Path(d) / "stream.bin"
    p.write_bytes(bytes.fromhex("41034104"))
    assert run("stream", "ref:wasm-mini", str(p), "100") == "100: wasm.i32.const 3 [2]\n102: wasm.i32.const 4 [2]"
    p.write_bytes(bytes.fromhex("41034180"))
    fails("stream", "ref:wasm-mini", str(p), "10", error=b"truncated stream at 12",
          output=b"10: wasm.i32.const 3 [2]\n")

assert run("stream", "ref:wasm-mini", "-", "0X10", data=b"\x41\x0d\x41\x1a") == (
    "16: wasm.i32.const 13 [2]\n18: wasm.i32.const 26 [2]"
)
assert run("stream", "ref:wasm-mini", "-", data=b"") == ""
fails("stream", "ref:wasm-mini", "-", "-1", error=b"invalid stream offset", data=b"")
fails("stream", "ref:wasm-mini", "-", "10", error=b"stream at 12:",
      data=b"\x41\x03\xff", output=b"10: wasm.i32.const 3 [2]\n")

# One instruction crosses the 4096-byte stream read boundary.
data = b"\x41\x83\x00" + b"\x41\x03" * 2046 + b"\x41\x84\x00"
lines = run("stream", "ref:wasm-mini", "-", data=data).splitlines()
assert len(lines) == 2048
assert lines[-2:] == ["4093: wasm.i32.const 3 [2]", "4095: wasm.i32.const 4 [3]"]
