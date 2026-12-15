#!/usr/bin/env python3
"""Standalone Linux x86-64 integration tests.

Run: python3 regression_integration.py /path/to/objchain [cc [objchain-link-ccamr]]
Requires a native compiler driver and GNU-compatible assembler, linker, ar and readelf.
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

BIN = str(Path(sys.argv[1]).resolve())
CC = sys.argv[2] if len(sys.argv) > 2 else "cc"
CCAMR = str(Path(sys.argv[3]).resolve()) if len(sys.argv) > 3 else None
sys.argv = sys.argv[:1]


class Integration(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="objchain-regression-")
        self.cwd = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def run_cmd(self, *args, status=0):
        result = subprocess.run([str(x) for x in args], cwd=self.cwd,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                timeout=20)
        self.assertEqual(result.returncode, status,
                         f"{args}: {result.returncode}\n{result.stderr.decode(errors='replace')}")
        return result

    def oc(self, *args, status=0):
        return self.run_cmd(BIN, *args, status=status)

    def asm(self, name, text):
        (self.cwd / (name + ".s")).write_text(
            text + '\n.section .note.GNU-stack,"",@progbits\n')
        self.run_cmd(CC, "-c", name + ".s", "-o", name + ".o")

    def library_inputs(self):
        self.asm("start", """
            .globl _start
            .text
        _start:
            call answer
            mov %eax,%edi
            mov $60,%eax
            syscall
        """)
        self.asm("helper_with_a_long_member_name", ".globl helper\n.text\nhelper: mov $42,%eax\nret")
        self.asm("answer", ".globl answer\n.text\nanswer: jmp helper")
        self.asm("unused", ".globl unused, _start\n.text\nunused:\n_start: ret")
        (self.cwd / "good libs").mkdir()
        (self.cwd / "other libs").mkdir()
        self.run_cmd("ar", "rcs", "good libs/libanswer.a",
                     "helper_with_a_long_member_name.o", "answer.o", "unused.o")
        self.run_cmd("ar", "rcs", "other libs/libanswer.a", "unused.o")

    def test_native_archives_rescan_members_and_respect_input_order(self):
        self.library_inputs()
        archive = "good libs/libanswer.a"
        self.oc("link-static", "_start", "native", "start.o", archive)
        self.run_cmd("./native", status=42)
        self.oc("link-rel", "partial.o", "start.o", archive)
        self.run_cmd("ld", "-o", "host", "partial.o")
        self.run_cmd("./host", status=42)
        result = self.oc("link-static", "_start", "keep", archive, "start.o", status=1)
        self.assertIn(b"duplicate strong definition", result.stderr)
        self.assertFalse((self.cwd / "keep").exists())

        self.run_cmd("ar", "rcs", "entry.a", "start.o", "answer.o",
                     "helper_with_a_long_member_name.o")
        self.oc("link-static", "_start", "entry", "entry.a")
        self.run_cmd("./entry", status=42)
        self.run_cmd("ar", "rcs", "only-answer.a", "answer.o", "helper_with_a_long_member_name.o")
        result = self.oc("link-static", "_start", "keep", "only-answer.a", "start.o", status=1)
        self.assertIn(b"unresolved static reference: answer", result.stderr)
        self.oc("link-static", "_start", "rescan", "only-answer.a", "start.o", "only-answer.a")
        self.run_cmd("./rescan", status=42)

    def test_archive_weak_reference_does_not_extract_member(self):
        self.asm("weak", ".weak optional\n.data\n.quad optional")
        self.asm("optional", ".globl optional\n.data\noptional: .long 1")
        self.run_cmd("ar", "rcs", "liboptional.a", "optional.o")
        self.oc("link-rel", "partial.o", "weak.o", "liboptional.a")
        symbols = self.run_cmd("readelf", "-sW", "partial.o").stdout
        self.assertTrue(any(b"WEAK" in line and b"UND" in line and line.endswith(b"optional")
                            for line in symbols.splitlines()))

    def test_native_gnu_input_script(self):
        self.library_inputs()
        (self.cwd / "configs").mkdir()
        script = self.cwd / "configs" / "link.ld"
        script.write_text('/* relative to the script */\nENTRY(_start);\n'
                          'INPUT("../start.o", -l:libanswer.a)\n'
                          'SEARCH_DIR("../good libs")\nSEARCH_DIR("../other libs")\n')
        self.oc("link-script", script, "native")
        self.run_cmd("./native", status=42)
        (self.cwd / "keep").write_bytes(b"untouched")
        for invalid, diagnostic in (
            ('INPUT("../start.o" -lmissing)', b"library 'missing' was not found"),
            ('INPUT("../start.o",)', b":1: expected a nonempty name"),
            ('INPUT("../start.o)', b":1: unterminated quoted name"),
            ('SECTIONS { .text : { *(.text) } }', b"use host-link"),
        ):
            script.write_text(invalid)
            result = self.oc("link-script", script, "keep", status=1)
            self.assertIn(diagnostic, result.stderr)
            self.assertEqual((self.cwd / "keep").read_bytes(), b"untouched")

    @unittest.skipUnless(CCAMR, "CCAMR link-plan tool was not built")
    def test_ccamr_returns_validated_link_plan(self):
        self.library_inputs()
        path = self.cwd / "plan.lua"
        path.write_text('local provider = "answer"\n'
                        'return { mode = "static", entry = "_start", '
                        'inputs = {"start.o", {library = provider}}, '
                        'search_dirs = {"good libs", "other libs"} }\n')
        self.run_cmd(CCAMR, path, "lua-program")
        self.run_cmd("./lua-program", status=42)
        (self.cwd / "keep").write_bytes(b"untouched")
        for invalid, diagnostic in (
            ('return {mode="static", inputs={[2]="start.o"}}', b"input must be a table"),
            ('return {mode="static", inputs={"start.o"}, output="oops"}', b"unexpected plan field"),
            ('return {mode="static", inputs={"start.o", {library="missing"}}}',
             b"library 'missing' was not found"),
        ):
            path.write_text(invalid)
            result = self.run_cmd(CCAMR, path, "keep", status=1)
            self.assertIn(diagnostic, result.stderr)
            self.assertEqual((self.cwd / "keep").read_bytes(), b"untouched")

    def test_partial_symbol_order_local_names_and_repeated_link(self):
        self.asm("start", """
            .globl _start
            .text
        _start:
            call first
            mov %eax,%ebx
            call second
            add %ebx,%eax
            mov %eax,%edi
            mov $60,%eax
            syscall
        """)
        for name, value in (("first", 17), ("second", 25)):
            self.asm(name, f"""
                .text
                .globl {name}
            {name}: mov local(%rip),%eax
                ret
                .data
            local: .long {value}
            """)
        # References come both before and after definitions across two links.
        self.oc("link-rel", "a.o", "second.o", "start.o")
        self.oc("link-rel", "b.o", "a.o", "first.o")
        self.run_cmd("ld", "-o", "host", "b.o")
        self.run_cmd("./host", status=42)
        self.oc("link-static", "_start", "native", "b.o")
        self.run_cmd("./native", status=42)

    def test_weak_strong_precedence_both_orders_and_undefined_weak(self):
        self.asm("start", """
            .weak absent
            .globl _start
            .text
        _start:
            call answer
            mov %eax,%edi
            mov $60,%eax
            syscall
            .data
            .quad absent
        """)
        self.asm("weak", ".weak answer\n.text\nanswer: mov $11,%eax\nret")
        self.asm("strong", ".globl answer\n.text\nanswer: mov $42,%eax\nret")
        for n, order in enumerate((("weak.o", "strong.o"), ("strong.o", "weak.o"))):
            self.oc("link-static", "_start", f"weak{n}", "start.o", *order)
            self.run_cmd(f"./weak{n}", status=42)
            self.oc("link-rel", f"weak{n}.o", "start.o", *order)
            self.run_cmd("ld", "-o", f"host{n}", f"weak{n}.o")
            self.run_cmd(f"./host{n}", status=42)

    def test_relocations_and_addends_in_native_and_host_links(self):
        self.asm("start", """
            .globl _start
            .text
        _start:
            mov abs64(%rip),%rax
            lea target+3(%rip),%rcx
            cmp %rcx,%rax
            jne fail
            mov abs32(%rip),%eax
            lea target+5(%rip),%rcx
            cmp %rcx,%rax
            jne fail
            mov abs32s(%rip),%eax
            lea target+7(%rip),%rcx
            cmp %rcx,%rax
            jne fail
            lea pcfield(%rip),%rax
            mov pcfield(%rip),%rcx
            add %rax,%rcx
            lea target+9(%rip),%rax
            cmp %rax,%rcx
            jne fail
            mov $42,%edi
            jmp exit
        fail: mov $1,%edi
        exit: mov $60,%eax
            syscall
            .data
        abs64: .quad target+3
        abs32: .long target+5
        abs32s: .long 0
            .reloc abs32s, R_X86_64_32S, target+7
        pcfield: .quad target+9-.
        """)
        self.asm("target", ".globl target\n.data\ntarget: .zero 32")
        relocs = self.run_cmd("readelf", "-rW", "start.o").stdout
        for kind in (b"R_X86_64_64", b"R_X86_64_32 ", b"R_X86_64_32S",
                     b"R_X86_64_PC32", b"R_X86_64_PC64"):
            self.assertIn(kind, relocs)
        self.oc("link-rel", "combined.o", "start.o", "target.o")
        self.run_cmd("ld", "-o", "host", "combined.o")
        self.run_cmd("./host", status=42)
        self.oc("link-static", "_start", "native", "start.o", "target.o")
        self.run_cmd("./native", status=42)

    def test_failures_preserve_existing_output(self):
        self.asm("one", ".globl duplicate\n.text\nduplicate: ret")
        self.asm("start", ".globl _start\n.text\n_start: call missing\nret")
        output = self.cwd / "keep"
        for args in (
            ("link-rel", "keep", "one.o", "one.o"),
            ("link-rel", "keep", "one.o", "does-not-exist.o"),
            ("link-static", "_start", "keep", "start.o"),
            ("link-static", "missing_entry", "keep", "one.o"),
        ):
            output.write_bytes(b"untouched")
            result = self.oc(*args, status=1)
            self.assertTrue(result.stderr)
            self.assertEqual(output.read_bytes(), b"untouched")

    def test_unknown_relocation_preserved_but_static_rejected(self):
        self.asm("unknown", """
            .globl _start
            .text
        _start: ret
            .data
        slot: .quad 0
            .reloc slot, R_X86_64_GOTPCREL, _start
        """)
        self.oc("link-rel", "partial.o", "unknown.o")
        self.assertIn(b"R_X86_64_GOTPCREL", self.run_cmd("readelf", "-rW", "partial.o").stdout)
        (self.cwd / "keep").write_bytes(b"untouched")
        result = self.oc("link-static", "_start", "keep", "partial.o", status=1)
        self.assertIn(b"unsupported", result.stderr.lower())
        self.assertEqual((self.cwd / "keep").read_bytes(), b"untouched")

    def test_compiler_generated_freestanding_program(self):
        (self.cwd / "main.c").write_text("""
            extern int compute(int);
            int values[4] = { 3, 5, 7, 11 };
            int scratch[4];
            void _start(void) {
                for (int i = 0; i < 4; ++i) scratch[i] = compute(values[i]);
                int result = scratch[0] + scratch[1] + scratch[2] + scratch[3];
                __asm__ volatile ("syscall" : : "a"(60), "D"(result) : "rcx", "r11", "memory");
                __builtin_unreachable();
            }
        """)
        (self.cwd / "compute.c").write_text("int compute(int x) { return x * 2 - 2; }\n")
        for name in ("main", "compute"):
            self.run_cmd(CC, "-c", "-O1", "-fno-pie", "-fno-stack-protector",
                         "-fno-asynchronous-unwind-tables", name + ".c", "-o", name + ".o")
        self.oc("link-static", "_start", "native", "main.o", "compute.o")
        self.run_cmd("./native", status=44)
        self.oc("link-rel", "partial.o", "main.o", "compute.o")
        self.run_cmd("ld", "-o", "host", "partial.o")
        self.run_cmd("./host", status=44)


if __name__ == "__main__":
    unittest.main(verbosity=2)
