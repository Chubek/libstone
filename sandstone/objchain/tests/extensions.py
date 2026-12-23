import pathlib
import struct
import subprocess
import sys
import tempfile
import os

binary, cc = sys.argv[1:]
def run(*args, expected=0):
    p = subprocess.run(args, capture_output=True, timeout=30)
    assert p.returncode == expected, (args, p.returncode, p.stderr)
    return p.stdout

with tempfile.TemporaryDirectory() as work:
    os.chdir(work)
    # Strong common definitions coalesce at max size and alignment.
    pathlib.Path("a.c").write_text("int shared; int answer(void){shared=42;return shared;}")
    pathlib.Path("b.c").write_text("long shared;")
    pathlib.Path("start.S").write_text(".global _start\n.text\n_start: call answer\nmov %eax,%edi\nmov $60,%eax\nsyscall\n.section .note.GNU-stack,\"\",@progbits\n")
    for f in ("a.c","b.c"):
        run(cc,"-fcommon","-fno-pie","-fno-stack-protector","-c",f)
    run(cc,"-c","start.S")
    run(binary,"link-rel","common.o","a.o","b.o")
    assert b"COM" in run("readelf","-sW","common.o")
    run(binary,"link-static","_start","common","start.o","common.o")
    run("./common",expected=42)
    # Non-common strong definition overrides common regardless of input order.
    pathlib.Path("strong.c").write_text("int shared=17;")
    run(cc,"-c","strong.c")
    for order in (("a.o","strong.o"),("strong.o","a.o")):
        run(binary,"link-rel","strong.o.tmp",*order)
        assert b" COM " not in run("readelf","-sW","strong.o.tmp")
    pathlib.Path("unused.S").write_text(".section .text.unused,\"ax\",@progbits\n.global unused\nunused: call missing\n.section .note.GNU-stack,\"\",@progbits\n")
    run(cc,"-c","unused.S")
    run(binary,"link-static","_start","fail","start.o","common.o","unused.o",expected=1)
    run(binary,"link-static-gc","_start","collected","start.o","common.o","unused.o")
    run("./collected",expected=42)
    # Compile a position-independent reference that uses a static GOT slot.
    pathlib.Path("pic.c").write_text("extern int shared; int answer(void){return shared;}")
    run(cc,"-fPIC","-c","pic.c")
    run(binary,"link-static","_start","got","start.o","pic.o","strong.o")
    run("./got",expected=17)
    # Independent byte checks for native instruction relocation.
    def image(target, flags, code, rel_type, expected, machine):
        source = (f"(objchain 2 {target} {flags}\n"
                  f" (section 1 6 4 {len(code)} 0 2e74657874 {code.hex()})\n"
                  " (symbol 0 0 4 18 0 5f7374617274)\n"
                  f" (symbol 0 4 4 18 0 746172676574)\n"
                  f" (reloc 0 1 {rel_type} 0 0)\n)\n")
        pathlib.Path("cross.sexp").write_text(source)
        run(binary,"from-sexp","cross.sexp","cross.o")
        run(binary,"link-static","_start","cross","cross.o")
        data=pathlib.Path("cross").read_bytes()
        assert struct.unpack_from("<H",data,18)[0]==machine
        entry=struct.unpack_from("<Q",data,24)[0]
        offset=entry-0x400000
        assert data[offset:offset+4]==expected, (data[offset:offset+4],expected)
    image("elf64-aarch64",0,bytes.fromhex("00000094000000d4"),283,bytes.fromhex("01000094"),183)
    image("elf64-riscv64",0,bytes.fromhex("ef00000073000000"),17,bytes.fromhex("ef004000"),243)
    # Native loader and format checks. No plugin or compiler in the link step.
    import ctypes
    pathlib.Path("lib.c").write_text("int number=42; int answer(void){return number;}")
    run(cc,"-fPIC","-c","lib.c")
    run(binary,"link-dynamic","-","libnative.so","lib.o")
    assert ctypes.CDLL("./libnative.so").answer()==42
    run(binary,"link-dynamic","_start","pie","start.o","--","./libnative.so")
    run("./pie",expected=42)
    pathlib.Path("raw").write_bytes(b"\xc3")
    for fmt in ("elf32","macho64","coff64"):
        run(binary,"emit-text",fmt,"_answerlong","raw",fmt)
    assert b"_answerlong" in run("readelf","-sW","elf32")
    assert b"_answerlong" in run("objdump","-t","coff64")
    mach=pathlib.Path("macho64").read_bytes()
    assert mach[:4]==bytes.fromhex("cffaedfe") and mach[208]==195
    assert mach[struct.unpack_from("<I",mach,200)[0]+1:].startswith(b"_answerlong\0")
    # Verify the opcode change, not just the executable result.
    pathlib.Path("load.S").write_text(".global answer\nanswer: mov shared@GOTPCREL(%rip),%rax\nmov (%rax),%eax\nret\n")
    run(cc,"-c","load.S")
    run(binary,"link-static","_start","relaxed","start.o","load.o","strong.o")
    assert b"\x48\x8d\x05" in pathlib.Path("relaxed").read_bytes()
    run("./relaxed",expected=17)
