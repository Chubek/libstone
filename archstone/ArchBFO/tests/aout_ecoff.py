#!/usr/bin/env python3
"""Format-specific regression tests. Run from ArchBFO: python3 tests/aout_ecoff.py."""
import pathlib
import struct
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parent.parent
cli = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "build" / "archbfo"


def run(path, command, fmt, valid=True):
    p = subprocess.run([str(cli), "--catalog", str(root / "formats"),
                        command, str(path), "--format", fmt],
                       text=True, capture_output=True)
    assert (p.returncode == 0) == valid, (p.stdout, p.stderr)
    return p.stdout


with tempfile.TemporaryDirectory(prefix="archbfo-formats-") as directory:
    path = pathlib.Path(directory) / "object"
    # GNU/Linux OMAGIC: two nlist entries, including a nameless one.
    b = bytearray(32 + 4 + 8 + 24 + 8)
    struct.pack_into("<8I", b, 0, 0x640107, 4, 0, 0, 24, 0, 8, 0)
    b[32:36] = b"ABCD"
    struct.pack_into("<II", b, 36, 1, 0x0d000001)
    struct.pack_into("<IBBHI", b, 44, 0, 1, 0, 0, 7)
    struct.pack_into("<IBBHI", b, 56, 4, 5, 0, 0, 9)
    struct.pack_into("<I", b, 68, 8)
    b[72:76] = b"foo\0"
    path.write_bytes(b)
    symbols = run(path, "symbols", "aout_i386")
    assert "name=foo" in symbols and "name= " in symbols
    reloc = run(path, "relocations", "aout_i386")
    assert "pcrel=0x1" in reloc and "symbol=0x1" in reloc
    for bad_length in (0, 3, 9):
        broken = bytearray(b)
        struct.pack_into("<I", broken, 68, bad_length)
        path.write_bytes(broken)
        run(path, "verify", "aout_i386", False)
    broken = bytearray(b)
    struct.pack_into("<I", broken, 56, 1)
    path.write_bytes(broken)
    run(path, "verify", "aout_i386", False)

    for endian, magic, name in (("<", 0x162, "ecoff_little"),
                                 (">", 0x160, "ecoff_big")):
        b = bytearray(72)
        struct.pack_into(endian + "HHIIIHH", b, 0, magic, 1, 123, 0, 0, 0, 0)
        b[20:25] = b".text"
        struct.pack_into(endian + "IIIIIIHHI", b, 28,
                         0x1000, 0x2000, 4, 60, 64, 0, 1, 0, 0x20)
        b[60:64] = b"ABCD"
        struct.pack_into(endian + "II", b, 64, 0x2001, 0x12345678)
        path.write_bytes(b)
        sections = run(path, "sections", name)
        assert "physical_address=0x1000" in sections and "address=0x2000" in sections
        relocs = run(path, "relocations", name)
        assert "address=0x2001" in relocs and "raw_info=0x12345678" in relocs
        path.write_bytes(b[:-1])
        run(path, "verify", name, False)

print("a.out and ECOFF format tests passed")
