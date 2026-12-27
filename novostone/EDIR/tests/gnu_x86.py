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

# These are the adapter's independent hand-written C++ golden cases.
# Check GNU as and, when available, the actual Python SimpleISA encoder.
vectors = [
    ("push rdi", "push", {"rd": "rdi"}, "57"),
    ("push r15", "push", {"rd": "r15"}, "41 57"),
    ("mov r15, [r9]", "mov_load", {"rd": "r15", "mem": "[r9]"}, "4d 8b 39"),
    ("mov rax, [r13]", "mov_load", {"rd": "rax", "mem": "[r13]"}, "49 8b 45 00"),
    ("mov rax, [r12]", "mov_load", {"rd": "rax", "mem": "[r12]"}, "49 8b 04 24"),
    ("mov r8, [rax+r9*8-128]", "mov_load", {"rd": "r8", "mem": "[rax+r9*8-128]"}, "4e 8b 44 c8 80"),
    ("mov rax, [rax+r12*1]", "mov_load", {"rd": "rax", "mem": "[rax+r12*1]"}, "4a 8b 04 20"),
    ("mov rax, [rax+r12*2]", "mov_load", {"rd": "rax", "mem": "[rax+r12*2]"}, "4a 8b 04 60"),
    ("mov rax, [rax+r12*4]", "mov_load", {"rd": "rax", "mem": "[rax+r12*4]"}, "4a 8b 04 a0"),
    ("mov rax, [rax+r12*8]", "mov_load", {"rd": "rax", "mem": "[rax+r12*8]"}, "4a 8b 04 e0"),
    ("mov rax, [rcx+rax*2]", "mov_load", {"rd": "rax", "mem": "[rcx+rax*2]"}, "48 8b 04 41"),
    ("mov rax, [r9*4+128]", "mov_load", {"rd": "rax", "mem": "[r9*4+128]"}, "4a 8b 04 8d 80 00 00 00"),
    ("mov rax, [rip-4]", "mov_load", {"rd": "rax", "mem": "[rip-4]"}, "48 8b 05 fc ff ff ff"),
    ("movss xmm0, [r8+128]", "movss_mem", {"rd": "xmm0", "mem": "[r8+128]"}, "f3 41 0f 10 80 80 00 00 00"),
]
with tempfile.TemporaryDirectory() as d:
    p = pathlib.Path(d)
    source = p / "test.s"
    source.write_text(".intel_syntax noprefix\n.text\n" + "\n".join(v[0] for v in vectors) + "\n")
    subprocess.run([assembler, "--64", "-o", str(p/"test.o"), str(source)], check=True)
    subprocess.run([objcopy,"-O","binary","-j",".text",str(p/"test.o"),str(p/"test.bin")],check=True)
    expected=b"".join(bytes.fromhex(v[3]) for v in vectors)
    actual=(p/"test.bin").read_bytes()
    assert actual==expected,(actual.hex(),expected.hex())
    print(f"GNU as/objcopy matches {len(vectors)} EDIR adapter golden vectors.")

native_dir = pathlib.Path(__file__).resolve().parents[3] / "sandstone" / "isa"
if (native_dir / "simple_isa.py").is_file():
    sys.path.insert(0,str(native_dir))
    import simple_isa
    native = simple_isa.load(native_dir / "x86.isa")
    for _, op, args, hx in vectors:
        actual = native.encode(op, **args)
        assert actual==bytes.fromhex(hx), (op,args,actual.hex(),hx)
    for bad in ["[rax+rsp]", "[rax+rsp*2]", "[rip+rax]", "[rip+rip]", "[rax-rbx]"]:
        try:
            native.encode("mov_load", rd="rax", mem=bad)
        except simple_isa.ISAError:
            pass
        else:
            raise AssertionError(f"invalid memory source accepted: {bad}")
    print(f"Python SimpleISA matches {len(vectors)} adapter golden vectors, rejects malformed addresses.")
