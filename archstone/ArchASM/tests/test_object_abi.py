import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tempfile
import unittest

from archasm.api import assembler
from archasm.assembler import Assembler
from archasm.native import Error


FORMATS = Path(__file__).resolve().parents[2] / "ArchBFO" / "formats"


class ObjectABI(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.directory = Path(work.name)

    def require_tool(self, name):
        tool = shutil.which(name)
        if not tool:
            self.skipTest(f"{name} is unavailable")
        return tool

    def archlld(self):
        linker = os.environ.get("ARCHASM_TEST_ARCHLLD") or shutil.which("archlld")
        if not linker:
            self.skipTest("ArchLLD CLI unavailable; set ARCHASM_TEST_ARCHLLD")
        return linker, "--formats", FORMATS

    def run_tool(self, *args):
        process = subprocess.run([str(x) for x in args], capture_output=True, text=True)
        self.assertEqual(process.returncode, 0, f"{args}: {process.stdout}\n{process.stderr}")
        return process.stdout

    def artifact(self, name, result):
        path = self.directory / name
        path.write_bytes(result.artifact)
        return path

    def reference(self, target, source, *flags):
        clang = self.require_tool("clang")
        asm = self.directory / f"{target}.s"
        obj = asm.with_suffix(".o")
        asm.write_text(source)
        self.run_tool(clang, "-target", target, *flags, "-c", asm, "-o", obj)
        return obj

    def test_o32_rel_uses_in_place_addends(self):
        readelf = self.require_tool("readelf")
        little = assembler("MIPS32")
        # The shipped profile is little-endian. Exercise the big-endian
        # object writer using an explicit identity and data-only input.
        big = Assembler(dict(little.db, endian="big"), native=little.native)
        for endian, arch, triple, options in [
            ("little", little, "mipsel-linux-gnu", {}),
            ("big", big, "mips-linux-gnu", {"machine": 8, "elf_flags": 0x50001000}),
        ]:
            with self.subTest(endian=endian):
                result = arch.assemble(
                    ".extern value\n.data\n.long 7, value-4, value+3\n", format="elf", **options
                )
                obj = self.artifact(f"archasm-{endian}.o", result)
                reference = self.reference(triple, ".data\n.word 7, value-4, value+3\n",
                                           "-march=mips32", "-mabi=o32", "-fno-pic", "-mno-abicalls")
                for path in (obj, reference):
                    report = self.run_tool(readelf, "-h", "-r", "-x", ".data", path)
                    self.assertIn("0x50001000, o32, mips32", report)
                    self.assertIn("Relocation section '.rel.data'", report)
                    self.assertNotIn(".rela.data", report)
                    self.assertRegex(report, r"00000004\s+\w+\s+R_MIPS_32\s+\w+\s+value")
                    self.assertRegex(report, r"00000008\s+\w+\s+R_MIPS_32\s+\w+\s+value")
                    data = [n.to_bytes(4, endian).hex() for n in (7, 0xFFFFFFFC, 3)]
                    self.assertIn(" ".join(data), report)
                self.assertEqual([r.addend for r in result.relocations], [-4, 3])
        for expression, message, options in [
            ("value", "O32 identity", {"elf_flags": 0}),
            ("value", "O32 identity", {"elf_flags": 0x50001020}),
            ("value+4294967296", "implicit addend overflow", {}),
            ("value-2147483649", "implicit addend overflow", {}),
            ("@value", "no compatible ArchBFO relocation policy", {}),
        ]:
            with self.subTest(expression=expression, options=options):
                with self.assertRaisesRegex(Error, message):
                    little.assemble(f".extern value\n.data\n.long {expression}", format="elf", **options)

    def test_elf64_data_relocations_match_clang(self):
        readobj = self.require_tool("llvm-readobj")
        for arch, triple, names in [
            ("AArch64", "aarch64-linux-gnu", ["R_AARCH64_ABS64", "R_AARCH64_ABS32", "R_AARCH64_ABS16"]),
            ("RISCV64IM", "riscv64-linux-gnu", ["R_RISCV_64", "R_RISCV_32"]),
        ]:
            with self.subTest(arch=arch):
                data = ".data\n.quad value-4\n.long value+3\n"
                if arch == "AArch64":
                    data += ".short value+5\n"
                result = assembler(arch).assemble(".extern value\n" + data, format="elf")
                obj = self.artifact(f"archasm-{arch}.o", result)
                reference = self.reference(triple, data)
                for path in (obj, reference):
                    report = self.run_tool(readobj, "--relocations", path)
                    for offset, kind, addend in zip((0, 8, 12), names, (0xFFFFFFFFFFFFFFFC, 3, 5)):
                        self.assertIn(f"0x{offset:X} {kind} value 0x{addend:X}", report)

    def test_coff_section_aux_records_and_symbol_remap(self):
        readobj = self.require_tool("llvm-readobj")
        data = ".quad an_external_symbol-4\n.long an_external_symbol+3\n"
        for arch, triple, prefix in [
            ("AMD64", "x86_64-windows-msvc", "IMAGE_REL_AMD64"),
            ("AArch64", "aarch64-windows-msvc", "IMAGE_REL_ARM64"),
        ]:
            with self.subTest(arch=arch):
                source = '.extern an_external_symbol\n.section .longsection,"aw",32\n' + data
                result = assembler(arch).assemble(source + ".bss\n.zero 5\n", format="coff")
                obj = self.artifact(f"archasm-{arch}.obj", result)
                reference = self.reference(triple, '.section .longsection,"dw"\n.p2align 5\n' +
                                           data + ".bss\n.zero 5\n")
                for path in (obj, reference):
                    report = self.run_tool(readobj, "--sections", "--symbols", "--relocations",
                                           "--hex-dump=.longsection", path)
                    self.assertIn("IMAGE_SCN_ALIGN_32BYTES", report)
                    self.assertIn(f"0x0 {prefix}_ADDR64 an_external_symbol", report)
                    self.assertIn(f"0x8 {prefix}_ADDR32 an_external_symbol", report)
                    self.assertIn("fcffffff ffffffff 03000000", report)
                    for name, length, nreloc, checksum in [
                        (".longsection", 12, 2, "0x7BDC6418"), (".bss", 5, 0, "0x0")
                    ]:
                        self.assertRegex(report, r"(?s)Symbol \{\s+Name: " + re.escape(name) +
                                         r"(?:(?!Symbol \{).)*AuxSymbolCount: 1\s+AuxSectionDef \{\s+" +
                                         rf"Length: {length}\s+RelocationCount: {nreloc}\s+" +
                                         rf"LineNumberCount: 0\s+Checksum: {checksum}\b")

    def test_macho_symbol_partitions_and_segment_layout(self):
        objdump = self.require_tool("llvm-objdump")
        readobj = self.require_tool("llvm-readobj")
        source = """
.extern _weakref
.weak _weakref
.global _func
.text
_func: .long 1
.bss
.align 16
_local: .zero 5
.data
.align 32
.global _pointer
.hidden _pointer
_pointer: .quad _weakref-4
.weak _weakdef
_weakdef: .quad _local
"""
        for arch, prefix in [("AMD64", "X86_64"), ("AArch64", "ARM64")]:
            with self.subTest(arch=arch):
                result = assembler(arch).assemble(source, format="macho")
                obj = self.artifact(f"archasm-{arch}.o", result)
                report = self.run_tool(readobj, "--symbols", "--relocations", obj)
                self.assertIn(f"0x8 0 3 1 {prefix}_RELOC_UNSIGNED 0 _local", report)
                self.assertIn(f"0x0 0 3 1 {prefix}_RELOC_UNSIGNED 0 _weakref", report)
                self.assertIn("PrivateExtern", report)
                self.assertIn("WeakDef (0x80)", report)
                self.assertIn("WeakRef (0x40)", report)
                header = self.run_tool(objdump, "--macho", "--private-headers", obj)
                self.assertIn("LC_DYSYMTAB", header)
                for key, value in [("nlocalsym", 1), ("iextdefsym", 1), ("nextdefsym", 3),
                                   ("iundefsym", 4), ("nundefsym", 1)]:
                    self.assertRegex(header, rf"\b{key}\s+{value}\b")
                fileoff = int(re.search(r"\bfileoff (\d+)", header).group(1))
                self.assertRegex(header, r"filesize 48\b")
                self.assertRegex(header, r"vmsize 0x0*35\b")
                self.assertRegex(header, rf"(?s)sectname __data\b.*?addr 0x0*20\b.*?offset {fileoff + 32}\b")
                self.assertRegex(header, r"(?s)sectname __bss\b.*?addr 0x0*30\b.*?offset 0\b")

    def test_non_elf_tls_section_flags_fail_closed(self):
        for kind in ("coff", "macho"):
            with self.subTest(kind=kind), self.assertRaisesRegex(Error, "unsupported .* section flags"):
                assembler("AArch64").assemble('.section .tls,"awT"\n.long 0', format=kind)

    def test_archlld_amd64_multi_object_link_and_proof(self):
        cli = self.archlld()
        result = assembler("AMD64").assemble("""
.text
.global transform
.type transform,@function
transform: not rdi
.byte 0xc3
.size transform, .-transform
.data
.weak value
value: .quad 1
.global absolute_pointer, pc_pointer
absolute_pointer: .quad value+1
pc_pointer: .long @value-4
.bss
.global uninitialized
uninitialized: .zero 8
""", format="elf")
        obj = self.artifact("archasm.o", result)
        driver = self.reference("x86_64-linux-gnu", """
.text
.globl _start
_start:
    lea value+1(%rip), %rax
    cmp %rax, absolute_pointer(%rip)
    jne failure
    movslq pc_pointer(%rip), %rax
    lea pc_pointer+4(%rip), %rcx
    add %rcx, %rax
    lea value(%rip), %rcx
    cmp %rcx, %rax
    jne failure
    cmpq $0, uninitialized(%rip)
    jne failure
    mov value(%rip), %rdi
    call transform
    jmp exit
failure:
    mov $1, %edi
exit:
    mov $60, %eax
    syscall
.data
.globl value
value: .quad -43
""")
        image, proof = self.directory / "program", self.directory / "program.llxproof"
        self.run_tool(*cli, "link", "-o", image, "--proof", proof, "--entry", "_start", obj, driver)
        self.run_tool(*cli, "verify", image, proof)
        readelf = self.require_tool("readelf")
        self.assertIn("EXEC (Executable file)", self.run_tool(readelf, "-h", image))
        if platform.system() == "Linux" and platform.machine() == "x86_64":
            process = subprocess.run([image], capture_output=True)
            self.assertEqual(process.returncode, 42, process.stderr)

    def test_amd64_coff_to_pe_and_archlld_virtual_load(self):
        cli = self.archlld()
        ld = self.require_tool("ld")
        readobj = self.require_tool("llvm-readobj")
        emulations = subprocess.run([ld, "-V"], capture_output=True, text=True)
        if emulations.returncode or "i386pep" not in emulations.stdout:
            self.skipTest("GNU ld i386pep emulation unavailable")
        result = assembler("AMD64").assemble("""
.text
.global entry
entry: not rax
.byte 0xc3
.data
.extern value
.global pointer
pointer: .quad value+3
""", format="coff")
        obj = self.artifact("archasm.obj", result)
        provider = self.reference("x86_64-windows-msvc", ".data\n.globl value\nvalue: .quad 5\n")
        image = self.directory / "program.exe"
        preferred = 0x140000000
        self.run_tool(ld, "-mi386pep", "--image-base", hex(preferred), "--entry", "entry",
                      "-o", image, obj, provider)
        report = self.run_tool(readobj, "--coff-basereloc", "--hex-dump=.data", image)
        row = re.search(r"(?m)^(0x[0-9A-Fa-f]+) ([0-9A-Fa-f]{8} [0-9A-Fa-f]{8}) 05000000 00000000", report)
        self.assertIsNotNone(row, report)
        address = int(row.group(1), 16)
        self.assertEqual(int.from_bytes(bytes.fromhex(row.group(2)), "little"), address + 8 + 3)
        self.assertRegex(report, rf"Type: DIR64\s+Address: 0x{address - preferred:X}\b")
        base = 0x150000000
        loaded = json.loads(self.run_tool(*cli, "virtual-load", image, "--base", hex(base)))
        self.assertEqual((loaded["format"], loaded["base"], loaded["preferred_base"]),
                         ("pe64", base, preferred))
        self.assertTrue(any(region["address"] == base + address - preferred and region["permissions"] == 3
                            for region in loaded["regions"]))


if __name__ == "__main__":
    unittest.main()
