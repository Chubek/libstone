import subprocess
import sys
import tempfile
from pathlib import Path
ged = sys.argv[1]
def run(*a, ok=True):
    p = subprocess.run([ged, *a], text=True, capture_output=True)
    assert (p.returncode == 0) == ok, (a, p.returncode, p.stdout, p.stderr)
    return p.stdout.strip()
assert run("encode", "ref:rv64-mini", "rv64.add", "1", "2", "3") == "b3003100"
assert run("--byte-table", "decode", "ref:wasm-mini", "418300") == "wasm.i32.const 3 [3]"
assert run("reencode", "ref:wasm-mini", "418300", "canonical") == "4103"
assert run("reencode", "ref:wasm-mini", "418300", "exact") == "418300"
assert run("relocate", "ref:rv64-mini", "rv64.beq", "0x1000", "1", "2", "@loop", "--", "loop=0x1008") == "63842000"
run("relocate", "ref:rv64-mini", "rv64.beq", "0x1000", "1", "2", "@loop", "--", ok=False)
run("reencode", "ref:wasm-mini", "41034104", "exact", ok=False)
with tempfile.TemporaryDirectory() as d:
    p = Path(d) / "stream.bin"
    p.write_bytes(bytes.fromhex("41034104"))
    assert run("stream", "ref:wasm-mini", str(p), "100") == "100: wasm.i32.const 3 [2]\n102: wasm.i32.const 4 [2]"
    p.write_bytes(bytes.fromhex("4180"))
    run("stream", "ref:wasm-mini", str(p), ok=False)
