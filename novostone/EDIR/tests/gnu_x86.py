"""Independent native x86 byte oracle for the reference C++ golden cases."""
import pathlib
import subprocess
import sys
import tempfile

assembler, objcopy = sys.argv[1:]
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d)
    source = p / "test.s"
    source.write_text(".intel_syntax noprefix\n.text\nadd rax, rbx\nadd r9, r10\nmovabs r9, 0x123456789abcdef0\nnop\nret\nSelf: jmp Self\n")
    subprocess.run([assembler, "--64", "-o", str(p/"test.o"), str(source)], check=True)
    subprocess.run([objcopy,"-O","binary","-j",".text",str(p/"test.o"),str(p/"test.bin")],check=True)
    expected=bytes.fromhex("48 01 d8 4d 01 d1 49 b9 f0 de bc 9a 78 56 34 12 90 c3 eb fe")
    actual=(p/"test.bin").read_bytes()
    assert actual==expected,(actual.hex(),expected.hex())
    print("GNU as/objcopy oracle matches EDIR x86 reference goldens.")
