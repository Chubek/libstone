import pathlib
import struct
import subprocess
import sys
import tempfile

case, bin_, cc, *features = sys.argv[1:]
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
        # Give both GCC and Clang enough debug data for compression to save space.
        fields = "".join(f"    long fixture_field_{index};\n" for index in range(64))
        put("ref.c", "extern long payload; long *ptr = &payload; long zero[8];\n"
            "struct debug_fixture {\n" + fields + "} fixture;\n")
        run(cc, "-g", "-c", "ref.c", "-o", "raw.o")
        run("objcopy", "--compress-debug-sections=zlib", "--remove-section=.llvm_addrsig",
            "raw.o", "ref.o")
        raw = pathlib.Path("ref.o").read_bytes()
        shoff = struct.unpack_from("<Q", raw, 40)[0]
        shnum = struct.unpack_from("<H", raw, 60)[0]
        compressed = next(shoff + 64*i for i in range(shnum)
                          if struct.unpack_from("<Q", raw, shoff + 64*i + 8)[0] & 0x800)
        bad = bytearray(raw)
        offset = struct.unpack_from("<Q", bad, compressed + 24)[0]
        struct.pack_into("<I", bad, offset, 0xffffffff)  # unsupported compression
        pathlib.Path("compressed-bad.o").write_bytes(bad)
        call("to-sexp", "compressed-bad.o", expected=1)
        before = call("to-sexp", "ref.o").stdout
        pathlib.Path("ref.sexp").write_bytes(before)
        call("from-sexp", "ref.sexp", "again.o")
        assert call("to-sexp", "again.o").stdout == before
        run("readelf", "-SWsr", "again.o")
        put("main.c", "long payload; extern long *ptr; int main(void) { return ptr != &payload; }")
        run(cc, "main.c", "again.o", "-o", "rt")
        run("./rt")
        # Symbol zero in ELF is distinct from a real absolute symbol; no-op
        # relocations should survive a round trip as well.
        put("null.sexp", "(objchain 1\n"
            " (section 1 3 8 8 0 2e64617461 0000000000000000)\n"
            " (reloc 0 4294967295 1 0 42)\n"
            " (reloc 0 4294967295 0 8 0)\n)\n")
        call("from-sexp", "null.sexp", "null.o")
        assert call("to-sexp", "null.o").stdout == pathlib.Path("null.sexp").read_bytes()
        call("link-rel", "null-partial.o", "null.o")
        assert call("to-sexp", "null-partial.o").stdout == pathlib.Path("null.sexp").read_bytes()

        # Clang emits this linker optimization hint by default on ELF.
        import shutil
        clang = shutil.which("clang")
        if clang:
            run(clang, "-faddrsig", "-c", "ref.c", "-o", "clang.o")
            assert b".llvm_addrsig" in run("readelf", "-SW", "clang.o").stdout
            call("link-rel", "clang-partial.o", "clang.o")
            run(cc, "main.c", "clang-partial.o", "-o", "clang-rt")
            run("./clang-rt")
    elif case == "targets":
        for target, flags, relocation in (("elf64-aarch64", 0, 257),
                                           ("elf64-riscv64", 5, 2)):
            # One absolute relocation; use a null symbol to check that no
            # synthetic symbol is inserted during ELF conversion.
            source = (f"(objchain 2 {target} {flags}\n"
                      " (section 1 3 8 8 0 2e64617461 0000000000000000)\n"
                      f" (reloc 0 4294967295 {relocation} 0 0)\n)\n").encode()
            pathlib.Path("target.sexp").write_bytes(source)
            output = target + ".o"
            call("from-sexp", "target.sexp", output)
            assert call("identify", output).stdout == (target + "\n").encode()
            assert call("to-sexp", output).stdout == source
            call("link-rel", "combined.o", output, output)
            assert (b"(objchain 2 " + target.encode()) in call("to-sexp", "combined.o").stdout
            call("link-static", "_start", "unsupported", output, expected=1)
            assert not pathlib.Path("unsupported").exists()
        call("link-rel", "mixed.o", "elf64-aarch64.o", "elf64-riscv64.o", expected=1)
        assert not pathlib.Path("mixed.o").exists()

        for target, code, name, width in (
            ("elf64-x86-64", 42, "REX_GOTPCRELX", 4),
            ("elf64-aarch64", 311, "ADR_GOT_PAGE", 4),
            ("elf64-riscv64", 35, "ADD32", 4),
            ("elf64-riscv64", 60, "SET_ULEB128", 1),
        ):
            put("target.sexp", f"(objchain 2 {target} 0\n"
                f" (section 1 3 4 {width} 0 2e64617461 {'00' * width})\n"
                f" (symbol 0 0 0 16 0 64617461)\n (reloc 0 0 {code} 0 0)\n)\n")
            call("from-sexp", "target.sexp", "target.o")
            assert f"type={code}({name})".encode() in call("dump", "target.o").stdout

        elf32 = bytearray(52)
        elf32[:7] = b"\x7fELF\x01\x01\x01"
        struct.pack_into("<HHI", elf32, 16, 1, 243, 1)  # ET_REL, EM_RISCV
        struct.pack_into("<H", elf32, 40, len(elf32))
        pathlib.Path("rv32.o").write_bytes(elf32)
        assert call("identify", "rv32.o").stdout == b"elf32-riscv32\n"
        call("dump", "rv32.o", expected=1)
        struct.pack_into("<H", elf32, 18, 62)  # EM_X86_64 cannot match ELF32
        pathlib.Path("bad-class.o").write_bytes(elf32)
        call("identify", "bad-class.o", expected=1)

        for cpu, target in ((0x01000007, "macho64-x86-64"), (0x0100000c, "macho64-aarch64")):
            pathlib.Path("thin.o").write_bytes(struct.pack("<8I", 0xfeedfacf, cpu, 0, 1, 0, 0, 0, 0))
            assert call("identify", "thin.o").stdout == (target + "\n").encode()
        pathlib.Path("thin.o").write_bytes(struct.pack("<7I", 0xfeedface, 24, 0, 1, 0, 0, 0))
        assert call("identify", "thin.o").stdout == b"macho32-riscv32\n"
        for machine, target, optional_size, magic in (
            (0x8664, "pe64-x86-64", 112, 0x20b), (0xaa64, "pe64-aarch64", 112, 0x20b),
            (0x5064, "pe64-riscv64", 112, 0x20b), (0x5032, "pe32-riscv32", 96, 0x10b),
        ):
            pe = bytearray(64 + 24 + optional_size)
            pe[:2] = b"MZ"
            struct.pack_into("<I", pe, 60, 64)
            pe[64:68] = b"PE\0\0"
            struct.pack_into("<H", pe, 68, machine)
            struct.pack_into("<HHH", pe, 84, optional_size, 0, magic)
            pathlib.Path("image.exe").write_bytes(pe)
            assert call("identify", "image.exe").stdout == (target + "\n").encode()
            pathlib.Path("image.exe").write_bytes(pe[:-1])
            call("identify", "image.exe", expected=1)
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
        asm("protected", ".globl item\n.protected item\n.text\nitem: ret")
        asm("hidden-ref", ".globl item\n.hidden item\n.data\n.quad item")
        call("link-rel", "visibility.o", "protected.o", "hidden-ref.o")
        symbols = run("readelf", "-sW", "visibility.o").stdout
        assert any(b"HIDDEN" in line and line.rstrip().endswith(b"item")
                   for line in symbols.splitlines())
        run("ld", "-r", "-o", "host-visibility.o", "protected.o", "hidden-ref.o")
        put("stack.s", '.section .note.GNU-stack,"x",@progbits\n')
        run(cc, "-c", "stack.s", "-o", "stack.o")
        for order in (("start.o", "answer.o", "stack.o"), ("stack.o", "start.o", "answer.o")):
            call("link-rel", "stack-partial.o", *order)
            run("ld", "-o", "stack-host", "stack-partial.o")
            stack = next(line for line in run("readelf", "-lW", "stack-host").stdout.splitlines()
                         if b"GNU_STACK" in line)
            assert b"RWE" in stack
            call("link-static", "_start", "stack-native", "stack-partial.o", expected=1)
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
        asm("empty-aligned", ".text\n.globl _start\n_start: lea empty(%rip),%rdi\n"
            "and $255,%edi\nmov $60,%eax\nsyscall\n"
            '.section .rodata,"a",@progbits\n.byte 1\n'
            '.section .empty,"a",@progbits\n.balign 256\nempty:')
        call("link-static", "_start", "empty-aligned", "empty-aligned.o")
        run("./empty-aligned")
        asm("aligned", ".text\n.globl _start\n_start:\n"
            "lea data(%rip),%rax\ntest $8191,%eax\njne fail\n"
            "lea bss(%rip),%rax\ntest $16383,%eax\njne fail\n"
            "mov data(%rip),%edi\nmov %edi,bss(%rip)\nmov bss(%rip),%edi\n"
            "jmp exit\nfail: mov $1,%edi\nexit: mov $60,%eax\nsyscall\n"
            ".data\n.balign 8192\ndata: .long 42\n"
            ".bss\n.balign 16384\nbss: .zero 4")
        call("link-static", "_start", "aligned", "aligned.o")
        run("./aligned", expected=42)
        asm("null-relocation", ".text\n.globl _start\n_start:\n"
            "mov data(%rip),%edi\nmov $60,%eax\nsyscall\n"
            ".data\ndata: .quad 0\n.reloc data, R_X86_64_64, 42")
        call("link-static", "_start", "null-relocation", "null-relocation.o")
        run("./null-relocation", expected=42)
    elif case == "source":
        put("first.c", "int first(void) { return 7; }\n")
        put("second.c", "extern int first(void);\n"
            "int second(void) { return first() + 1; }\n")
        run(cc, "-gdwarf-5", "-O0", "-fPIC", "-shared", "-Wl,--compress-debug-sections=zlib",
            "first.c", "second.c", "-o", "debug.so")
        addresses = {fields[2].decode(): int(fields[0], 16)
                     for line in run("nm", "-D", "--defined-only", "debug.so").stdout.splitlines()
                     if len(fields := line.split()) == 3}
        assert b"first.c:1:" in call("source", "debug.so", hex(addresses["first"])).stdout
        assert b"second.c:2:" in call("source", "debug.so", addresses["second"]).stdout
        call("source", "debug.so", "0", expected=1)
        call("source", "debug.so", "0x10000000000000000", expected=1)
        call("source", "debug.so", "-1", expected=1)
        run("objcopy", "--strip-debug", "debug.so", "stripped.so")
        call("source", "stripped.so", hex(addresses["second"]), expected=1)
    elif case == "malformed":
        help_result = call("--help")
        assert b"usage: objchain" in help_result.stdout and not help_result.stderr
        assert b"usage: objchain" in call(expected=2).stderr
        assert b"unknown command 'no-such-command'" in call("no-such-command", expected=2).stderr
        for args in (("dump",), ("dump", "a", "b"),
                     ("from-sexp", "a"), ("spec", "a"),
                     ("link-spec", "a"), ("link-rel", "out"),
                     ("link-static", "_start", "out"), ("host-link",)):
            result = call(*args, expected=2)
            assert ("wrong number of arguments for '%s'" % args[0]).encode() in result.stderr
        pair()
        data = pathlib.Path("start.o").read_bytes()
        for cut in (0, 4, 63, len(data)-1):
            pathlib.Path("bad.o").write_bytes(data[:cut])
            call("dump", "bad.o", expected=1)
        bad = bytearray(data)
        struct.pack_into("<Q", bad, 40, 2**64-1)
        pathlib.Path("bad.o").write_bytes(bad)
        call("to-sexp", "bad.o", expected=1)
        shoff = struct.unpack_from("<Q", data, 40)[0]
        shnum = struct.unpack_from("<H", data, 60)[0]
        headers = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + 64*i)
                   for i in range(shnum)]
        symidx = next(i for i, h in enumerate(headers) if h[1] == 2)
        relidx = next(i for i, h in enumerate(headers) if h[1] == 4)
        stridx = headers[symidx][6]
        def malformed(offset, fmt, value):
            bad = bytearray(data)
            struct.pack_into(fmt, bad, offset, value)
            pathlib.Path("bad.o").write_bytes(bad)
            call("to-sexp", "bad.o", expected=1)
        # Section metadata is discarded on import, so unsupported information
        # must not silently disappear in a round trip.
        malformed(shoff + 64*relidx + 8, "<Q", 2)  # SHF_ALLOC on RELA
        malformed(shoff + 64*symidx + 8, "<Q", 2)  # SHF_ALLOC on SYMTAB
        malformed(shoff + 64*symidx + 44, "<I", 0)  # invalid first global
        malformed(shoff + 64*symidx + 44, "<I", headers[symidx][5] // 24 + 1)
        malformed(shoff + 64*relidx, "<I", 0xffffffff)  # bad section name
        malformed(headers[stridx][4], "<B", 1)  # string table must start with NUL
        # A local symbol cannot occur at or after sh_info.
        first_global = headers[symidx][7]
        assert first_global < headers[symidx][5] // 24
        malformed(headers[symidx][4] + first_global*24 + 4, "<B", 0)
        put("bad.sexp", "(objchain 1 (section 1 0 1 2 0 2e78 00))")
        pathlib.Path("keep.o").write_bytes(b"keep")
        call("from-sexp", "bad.sexp", "keep.o", expected=1)
        assert pathlib.Path("keep.o").read_bytes() == b"keep"
    elif case == "host":
        pair()
        call("host-link", "ld", "-o", "host", "start.o", "answer.o")
        run("./host", expected=42)
        call("host-link", "true")
        put("capture.py", "import pathlib, sys\n"
            "pathlib.Path('args').write_text(repr(sys.argv[1:]))\n")
        call("host-link", sys.executable, "capture.py", "--help", "", "a b", ";")
        assert pathlib.Path("args").read_text() == "['--help', '', 'a b', ';']"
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
        run("ar", "rcs", "libanswer.a", "answer.o")
        put("plans/library.txl", "link::mode static\nlink::input ../start.o\n"
            "link::library answer\nlink::search-dir ..\n")
        call("link-spec", "plans/library.txl", "library-app")
        run("./library-app", expected=42)
        put("bad.txl", "obj::section .data progbits {alloc write} 8\n"
            "obj::zero 8\nobj::reloc 0 ABS64 missing\n")
        assert b"undeclared symbol" in call("spec", "bad.txl", "bad.o", expected=1).stderr
        assert not pathlib.Path("bad.o").exists()
        put("bad.txl", "obj::section .data progbits {badflag} 8\n")
        call("spec", "bad.txl", "bad.o", expected=1)
        for target, width, code, short, abi in (
            ("elf64-x86-64", 8, 1, "ABS64", "R_X86_64_64"),
            ("elf64-aarch64", 8, 257, "ABS64", "R_AARCH64_ABS64"),
            ("elf64-aarch64", 8, 1029, "TLS_DTPREL64", "R_AARCH64_TLS_DTPREL"),
            ("elf64-riscv64", 8, 2, "ABS64", "R_RISCV_64"),
            ("elf64-riscv64", 4, 57, "PCREL32", "R_RISCV_32_PCREL"),
        ):
            for kind, output in ((short, "short.o"), (abi, "abi.o"), (code, "numeric.o")):
                put("target.txl", f"obj::target {target}\n"
                    f"obj::section .data progbits {{alloc write}} {width}\n"
                    f"obj::import external\nobj::zero {width}\nobj::reloc 0 {kind} external\n")
                call("spec", "target.txl", output)
            assert call("identify", "abi.o").stdout == (target + "\n").encode()
            assert abi.encode() in run("readelf", "-rW", "abi.o").stdout
            assert pathlib.Path("abi.o").read_bytes() == pathlib.Path("short.o").read_bytes()
            assert pathlib.Path("abi.o").read_bytes() == pathlib.Path("numeric.o").read_bytes()
        for target, kinds in (
            ("elf64-x86-64", ("GLOB_DAT", "R_X86_64_GLOB_DAT", "6")),
            ("elf64-riscv64", ("SET_ULEB128", "R_RISCV_SET_ULEB128", "60")),
        ):
            for kind in kinds:
                put("target.txl", f"obj::target {target}\n"
                    "obj::section .data progbits {alloc write} 8\n"
                    f"obj::import external\nobj::zero 8\nobj::reloc 0 {kind} external\n")
                assert b"unsupported relocation" in call("spec", "target.txl", "blocked.o",
                                                          expected=1).stderr
                assert not pathlib.Path("blocked.o").exists()
        put("target.txl", "obj::target elf64-x86-64\n"
            "obj::section .data progbits {alloc write} 4\n"
            "obj::import external\nobj::zero 4\nobj::reloc 0 GOTPCREL external\n")
        call("spec", "target.txl", "target.o")
        assert b"GOTPCREL" in call("dump", "target.o").stdout
        put("target.txl", "obj::target elf32-riscv32\n")
        call("spec", "target.txl", "target.o", expected=1)
    elif case == "annotations":
        put("start.txl", """\
obj::section .text progbits {alloc exec} 16
obj::symbol _start global function
obj::bytes 90
obj::symbol marked global function
obj::loc ignored.s 100
obj::loc {src/entry source.s} 70 7
obj::bytes bf2a000000
obj::symbol leave global function
obj::loc src/exit.s 4
obj::bytes b83c0000000f05
obj::section .text.extra progbits {alloc exec} 4
obj::symbol extra global function
obj::loc {src/entry source.s} 21 3
obj::bytes c3
obj::section .note.GNU-stack progbits {} 1
""")
        put("other.txl", """\
obj::section .text progbits {alloc exec} 4
obj::symbol other global function
obj::loc src/other.s 33
obj::bytes c3
obj::section .note.GNU-stack progbits {} 1
""")
        call("spec", "start.txl", "start.o")
        call("spec", "other.txl", "other.o")
        lines = run("readelf", "--debug-dump=decodedline", "start.o").stdout
        assert b"entry source.s" in lines and b"exit.s" in lines and b"ignored.s" not in lines
        original = call("to-sexp", "start.o").stdout
        pathlib.Path("start.sexp").write_bytes(original)
        call("from-sexp", "start.sexp", "copied.o")
        assert call("to-sexp", "copied.o").stdout == original
        call("link-rel", "combined.o", "copied.o", "other.o")
        run("ld", "-o", "annotated", "combined.o")
        run("./annotated", expected=42)
        symbols = run("nm", "annotated").stdout.decode().splitlines()
        addresses = {fields[2]: fields[0] for fields in map(str.split, symbols) if len(fields) == 3}
        assert run("addr2line", "-e", "annotated", addresses["_start"]).stdout.startswith(b"??:")
        for symbol, source, line, column in (
            ("marked", "src/entry source.s", 70, 7),
            ("leave", "src/exit.s", 4, 0),
            ("extra", "src/entry source.s", 21, 3),
            ("other", "src/other.s", 33, 0),
        ):
            address = addresses[symbol]
            assert run("addr2line", "-e", "annotated", address).stdout.strip() == f"{source}:{line}".encode()
            if features == ["ON"]:
                assert call("source", "annotated", "0x" + address).stdout.strip() == (
                    f"{source}:{line}:{column}".encode())

        for target, code, abi in (
            ("elf64-aarch64", "c0035fd6", "R_AARCH64_ABS"),
            ("elf64-riscv64", "67800000", "R_RISCV_"),
        ):
            put("target.txl", f"obj::target {target}\n"
                "obj::section .text progbits {alloc exec} 4\n"
                f"obj::loc cross.s 9\nobj::bytes {code}\n")
            call("spec", "target.txl", "target.o")
            relocs = run("readelf", "-rW", "target.o").stdout
            assert (abi + "32").encode() in relocs and (abi + "64").encode() in relocs
            assert b"cross.s" in run("readelf", "--debug-dump=decodedline", "target.o").stdout

        pathlib.Path("keep.o").write_bytes(b"untouched")
        code = "obj::section .text progbits {alloc exec} 1\n"
        for script, diagnostic in (
            ("obj::loc bad.s 1\n", b"declare a code section first"),
            ("obj::section .data progbits {alloc write} 1\nobj::loc bad.s 1\n",
             b"requires an allocated executable PROGBITS section"),
            (code + "obj::loc bad.s 0\n", b"invalid DWARF source path, line, or column"),
            (code + "obj::bytes 90\nobj::loc bad.s 5\n", b"does not cover any code bytes"),
            (code + "obj::loc bad.s 5\nobj::bytes 90\nobj::section .debug_info progbits {} 1\n",
             b"conflict with an existing .debug_info section"),
        ):
            put("bad.txl", script)
            assert diagnostic in call("spec", "bad.txl", "keep.o", expected=1).stderr
            assert pathlib.Path("keep.o").read_bytes() == b"untouched"
    else:
        raise AssertionError(case)
