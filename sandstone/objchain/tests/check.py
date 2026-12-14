import pathlib
import struct
import subprocess
import sys
import tempfile

case, bin_, cc = sys.argv[1:]
examples = pathlib.Path(__file__).resolve().parents[1] / "examples"

def run(*args, expected=0):
    p = subprocess.run([str(x) for x in args], capture_output=True, timeout=20)
    if p.returncode != expected:
        raise AssertionError((args, p.returncode, p.stdout, p.stderr))
    return p

def put(path, data):
    pathlib.Path(path).write_text(data, encoding="utf-8")

def call(*args, expected=0):
    return run(bin_, *args, expected=expected)

def asm(name, text):
    put(name + ".s", text + '\n.section .note.GNU-stack,"",@progbits\n')
    run(cc, "-c", name + ".s", "-o", name + ".o")

def pair():
    asm("start", ".globl _start\n.text\n_start: call answer\nmov %eax,%edi\nmov $60,%eax\nsyscall\n")
    asm("answer", ".globl answer\n.text\nanswer: mov $42,%eax\nret\n")

with tempfile.TemporaryDirectory() as folder:
    import os
    os.chdir(folder)
    if case == "roundtrip":
        put("ref.c", "extern long payload; long *ptr = &payload; long zero[8];")
        run(cc, "-g", "-c", "ref.c", "-o", "ref.o")
        before = call("to-sexp", "ref.o").stdout
        pathlib.Path("ref.sexp").write_bytes(before)
        call("from-sexp", "ref.sexp", "again.o")
        assert call("to-sexp", "again.o").stdout == before
        run("readelf", "-SWsr", "again.o")
        put("main.c", "long payload; extern long *ptr; int main(void) { return ptr != &payload; }")
        run(cc, "main.c", "again.o", "-o", "rt")
        run("./rt")
    elif case == "partial":
        pair()
        call("link-rel", "joined.o", "start.o", "answer.o")
        assert b"answer" in call("dump", "joined.o").stdout
        run("ld", "-o", "joined", "joined.o")
        run("./joined", expected=42)
        call("link-rel", "duplicate.o", "answer.o", "answer.o", expected=1)
        assert not pathlib.Path("duplicate.o").exists()
        asm("weak", ".weak answer\n.text\nanswer: mov $13,%eax\nret")
        call("link-rel", "weak-strong.o", "start.o", "weak.o", "answer.o")
        run("ld", "-o", "weak-strong", "weak-strong.o")
        run("./weak-strong", expected=42)
    elif case == "static":
        pair()
        call("link-static", "_start", "native", "start.o", "answer.o")
        assert b"GNU_STACK" in run("readelf", "-lW", "native").stdout
        run("./native", expected=42)
        call("link-static", "_start", "unresolved", "start.o", expected=1)
        assert not pathlib.Path("unresolved").exists()
        asm("rw", ".text\n.globl _start\n_start: mov data(%rip),%edi\n"
            "mov %edi,bss(%rip)\nmov bss(%rip),%edi\nmov $60,%eax\nsyscall\n"
            ".data\ndata: .long 43\n.bss\n.balign 16\nbss: .zero 4")
        call("link-static", "_start", "rw", "rw.o")
        run("./rw", expected=43)
    elif case == "malformed":
        pair()
        data = pathlib.Path("start.o").read_bytes()
        for cut in (0, 4, 63, len(data)-1):
            pathlib.Path("bad.o").write_bytes(data[:cut])
            call("dump", "bad.o", expected=1)
        bad = bytearray(data)
        struct.pack_into("<Q", bad, 40, 2**64-1)
        pathlib.Path("bad.o").write_bytes(bad)
        call("to-sexp", "bad.o", expected=1)
        put("bad.sexp", "(objchain 1 (section 1 0 1 2 0 2e78 00))")
        pathlib.Path("keep.o").write_bytes(b"keep")
        call("from-sexp", "bad.sexp", "keep.o", expected=1)
        assert pathlib.Path("keep.o").read_bytes() == b"keep"
    elif case == "host":
        pair()
        call("host-link", "ld", "-o", "host", "start.o", "answer.o")
        run("./host", expected=42)
        call("host-link", "/nonexistent/objchain-ld", "-v", expected=1)
    elif case == "xtl":
        call("spec", examples / "reference.txl", "refs.o")
        assert b"R_X86_64_64" in run("readelf", "-rW", "refs.o").stdout
        call("spec", examples / "answer.txl", "answer.o")
        put("test.c", "long payload; extern long *payload_ptr; extern int answer(void);"
            "int main(void){return payload_ptr != &payload || answer() != 42;}")
        run(cc, "test.c", "refs.o", "answer.o", "-o", "xtl")
        run("./xtl")
        pair()
        pathlib.Path("plans").mkdir()
        put("plans/app.txl", "link::mode static\nlink::input ../start.o\n"
            "link::input ../answer.o\nlink::entry _start\n")
        call("link-spec", "plans/app.txl", "plan-app")
        run("./plan-app", expected=42)
        put("bad.txl", "obj::section .data progbits {alloc write} 8\n"
            "obj::zero 8\nobj::reloc 0 ABS64 missing\n")
        assert b"undeclared symbol" in call("spec", "bad.txl", "bad.o", expected=1).stderr
        assert not pathlib.Path("bad.o").exists()
        put("bad.txl", "obj::section .data progbits {badflag} 8\n")
        call("spec", "bad.txl", "bad.o", expected=1)
    else:
        raise AssertionError(case)
