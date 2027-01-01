import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from archasm.api import assembler
from archasm.native import Error


def run_tool(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


class DebugUnitTests(unittest.TestCase):
    def setUp(self):
        self.a = assembler("AMD64")

    def test_explicit_debug_variable_checks_object_type_and_extent(self):
        source = ".data\nvalue: .long 1\n.type value,@object\n.size value,.-value\n"
        for directive in (".debugvar value,u64", ".debugvar missing,u32", ".debugvar value,Thing",
                          ".debugvar value,u32\n.debugvar value,u32"):
            with self.subTest(directive=directive), self.assertRaises(Error):
                self.a.assemble(source + directive, format="elf", debug=True)
        with self.assertRaisesRegex(Error, "debug section collision: .debug_info"):
            self.a.assemble(source + ".debugvar value,u32\n.section .debug_info", format="elf", debug=True)
        result = self.a.assemble(source + ".debugvar value,u32", format="elf", debug=True)
        self.assertIn(".debug_info", {s.name for s in result.sections})
        self.assertNotIn(".debug_line", {s.name for s in result.sections})

    @unittest.skipUnless(shutil.which("readelf") and shutil.which("ld") and shutil.which("addr2line"),
                         "requires GNU binutils")
    def test_linked_units_relocate_all_section_offsets_and_addresses(self):
        first = self.a.assemble("""
            .global first
            .type first,@function
            first: not rax
            .size first,.-first
        """, name="first.s", format="elf", debug=True)
        second = self.a.assemble("""
            .section .text.extra,ax,16
            .global second
            .type second,@function
            .file "second.s"
            .loc 37,2
            second: not rbx
            .size second,.-second
            .data
            .long 0
            .global value
            .type value,@object
            value: .long -19
            .size value,.-value
            .debugvar value,i32
        """, name="second.s", format="elf", debug=True)
        with tempfile.TemporaryDirectory() as path:
            path = Path(path)
            a, b, executable = path / "a.o", path / "b.o", path / "linked"
            a.write_bytes(first.artifact)
            b.write_bytes(second.artifact)
            run_tool("ld", "-e", "first", "-o", executable, a, b)
            info = run_tool("readelf", "--debug-dump=info", executable)
            self.assertEqual(info.count("(DW_TAG_compile_unit)"), 2)
            self.assertRegex(info, r"Abbrev Offset: 0x[1-9a-f]")
            self.assertRegex(info, r"DW_AT_stmt_list\s+: 0x[1-9a-f]")
            self.assertRegex(info, r"DW_AT_ranges\s+: 0x[1-9a-f]")
            self.assertRegex(info, r"DW_AT_encoding\s+: 5\s+\(signed\)")
            self.assertRegex(info, r"DW_AT_high_pc\s+: 0x3")
            symbols = run_tool("readelf", "-Ws", executable)
            addresses = dict((name, address) for address, name in re.findall(
                r"^\s*\d+:\s+([0-9a-f]+).*?\s(first|second|value)$", symbols, re.MULTILINE))
            self.assertIn(f"DW_OP_addr: {addresses['value'].lstrip('0')}", info)
            self.assertEqual(run_tool("addr2line", "-f", "-e", executable, addresses["second"]).splitlines(),
                             ["second", "second.s:37"])

    @unittest.skipUnless(shutil.which("readelf"), "requires readelf")
    def test_cross_target_debug_relocations(self):
        for target, instruction, addr_size, reloc32, reloc_address in (
            ("AArch64", "add x1,x2,x3", 8, "R_AARCH64_ABS32", "R_AARCH64_ABS64"),
            ("RISCV64IM", "addi x1,x0,4", 8, "R_RISCV_32", "R_RISCV_64"),
            ("RISCV32", "addi x1,x0,4", 4, "R_RISCV_32", "R_RISCV_32"),
        ):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as path:
                obj = Path(path) / "debug.o"
                result = assembler(target).assemble(
                    f".type entry,@function\nentry: {instruction}\n.size entry,.-entry",
                    name="cross.s", format="elf", debug=True)
                obj.write_bytes(result.artifact)
                elf = run_tool("readelf", "-Wr", obj)
                info = run_tool("readelf", "--debug-dump=info", obj)
                self.assertIn(reloc32, elf)
                self.assertIn(reloc_address, elf)
                self.assertIn(f"Pointer Size:  {addr_size}", info)
                self.assertIn("(DW_TAG_subprogram)", info)

    @unittest.skipUnless(shutil.which("readelf"), "requires readelf")
    def test_big_endian_dwarf(self):
        source = Path(__file__).resolve().parents[2] / "ArchML" / "stdspec" / "mips32"
        with tempfile.TemporaryDirectory() as path:
            path = Path(path)
            shutil.copytree(source, path / "spec")
            spec = path / "spec" / "root.arch"
            spec.write_text(spec.read_text().replace("endian = little;", "endian = big;"))
            machine = assembler(spec)
            obj = path / "debug.o"
            obj.write_bytes(machine.assemble(".type entry,@function\nentry: addiu r1,r0,4\n.size entry,.-entry",
                name="be.s", format="elf", machine=8, elf_flags=0x50001000, debug=True).artifact)
            elf = run_tool("readelf", "-hWr", obj)
            self.assertIn("big endian", elf)
            self.assertIn("R_MIPS_32", elf)
            info = run_tool("readelf", "--debug-dump=info,decodedline", obj)
            self.assertIn("(DW_TAG_subprogram)", info)
            self.assertRegex(info, r"be\.s\s+2\s+0")
            self.assertRegex(info, r"DW_AT_high_pc\s+: 0x4")


if __name__ == "__main__":
    unittest.main()
