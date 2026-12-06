#!/usr/bin/env python3
"""Free-standing environment selection from the CLI, Cephyr.toml and triples."""

import os
from pathlib import Path
import subprocess
import tempfile
import textwrap
import unittest


CEPHYR = None


class EnvironmentTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="cephyr-environment-")
        self.addCleanup(scratch.cleanup)
        self.work = Path(scratch.name)
        self.env = dict(os.environ, XDG_CACHE_HOME=str(self.work / "cache"),
                        LC_ALL="C")
        self.env.pop("CEPHYR_CONFIG", None)
        self.macro_source = textwrap.dedent("""
            #if __STDC_HOSTED__ == 1
            cephyr_environment_hosted
            #elif __STDC_HOSTED__ == 0
            cephyr_environment_freestanding
            #else
            #error unexpected __STDC_HOSTED__ value
            #endif
        """).lstrip("\n")

    def write(self, name, text):
        path = self.work / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(text).lstrip("\n"), encoding="utf-8")
        return path

    def invoke(self, *args, inputs=None, input_text=None, ok=True, cwd=None):
        argv = list(inputs) if inputs is not None else ["-x", "c", "-"]
        result = subprocess.run(
            [CEPHYR, *args, *argv],
            cwd=cwd or self.work, env=self.env, input=input_text,
            capture_output=True, text=True, timeout=30,
        )
        self.assertEqual(result.returncode == 0, ok, result.stderr or result.stdout)
        return result

    def environment(self, *args, config=None):
        """Return hosted/freestanding as reported by __STDC_HOSTED__."""
        if config is not None:
            self.write("Cephyr.toml", config)
        text = self.invoke(*args, "-E", "-P", input_text=self.macro_source).stdout
        if "cephyr_environment_hosted" in text:
            return "hosted"
        self.assertIn("cephyr_environment_freestanding", text)
        return "freestanding"

    def test_cli_environment_and_freestanding_alias(self):
        self.assertEqual(self.environment("--environment=freestanding"), "freestanding")
        self.assertEqual(self.environment("--freestanding"), "freestanding")
        self.assertEqual(self.environment("--environment", "freestanding"), "freestanding")
        self.assertEqual(self.environment("--environment=hosted"), "hosted")
        self.assertEqual(self.environment("--hosted"), "hosted")
        self.assertEqual(self.environment(), "hosted")

    def test_ffreestanding_selects_the_environment(self):
        self.assertEqual(self.environment("-ffreestanding"), "freestanding")
        self.assertEqual(self.environment("-fhosted"), "hosted")
        rejected = self.invoke("-ffreestanding", "-fhosted", "-E", ok=False)
        self.assertIn("cephyr.environment.conflict", rejected.stderr)
        rejected = self.invoke("-ffreestanding", "--environment=hosted", "-E",
                               ok=False)
        self.assertIn("cephyr.environment.conflict", rejected.stderr)

    def test_freestanding_compiles_and_does_not_require_hosted_main(self):
        self.write("void-main.c", "void main(void) {}\n")
        source = ("-x", "c", "void-main.c")
        self.invoke("--freestanding", "-S", "-o", "void-main.s", inputs=source)
        self.assertTrue((self.work / "void-main.s").stat().st_size)
        self.invoke("--environment=freestanding", "-c", "-o", "void-main.o",
                    inputs=source)
        object_bytes = (self.work / "void-main.o").read_bytes()
        self.assertTrue(object_bytes.startswith(b"\x7fELF"))
        hosted = self.invoke("-c", "-o", "hosted.o", inputs=source, ok=False)
        self.assertIn("hosted 'main'", hosted.stderr)
        self.assertFalse((self.work / "hosted.o").exists())

    def test_freestanding_link_uses_only_user_runtime(self):
        # No -nostdlib: the environment itself must suppress the packaged CRT.
        # If crt0 were injected this link would fail on a duplicate _start.
        self.write("start.s", """
            .text
            .globl _start
            .type _start, @function
            _start:
                mov $60, %rax
                xor %rdi, %rdi
                syscall
        """)
        source = ("-x", "assembler", "start.s")
        self.invoke("--target=x86_64-linux-gnu", "--freestanding", "-static",
                    "-o", "freestanding-start", inputs=source)
        image = (self.work / "freestanding-start").read_bytes()
        self.assertTrue(image.startswith(b"\x7fELF"))
        hosted = self.invoke("--target=x86_64-linux-gnu", "-static",
                             "-o", "hosted-start", inputs=source, ok=False)
        self.assertNotEqual(hosted.returncode, 0)

    def test_freestanding_headers_are_minimal(self):
        self.write("stddef.c", """
            #include <stddef.h>
            #include <stdint.h>
            #include <stdarg.h>
            #include <stdbool.h>
            #include <stdalign.h>
            #include <stdnoreturn.h>
            #include <float.h>
            #include <iso646.h>
            #include <limits.h>
            #include <stdatomic.h>
            int freestanding_headers_work;
        """)
        source = ("-x", "c", "stddef.c")
        self.invoke("--freestanding", "-E", "-P", inputs=source)
        self.write("stdio.c", "#include <stdio.h>\nint x;\n")
        stdio = ("-x", "c", "stdio.c")
        rejected = self.invoke("--freestanding", "-E", inputs=stdio, ok=False)
        self.assertIn("stdio.h", rejected.stderr)
        rejected = self.invoke("--freestanding", "-nostdinc", "-E",
                               inputs=source, ok=False)
        self.assertIn("stddef.h", rejected.stderr)

    def test_freestanding_startup_and_libraries_can_be_requested(self):
        self.write("main.c", """
            int puts(const char *);
            int main(void) { return puts("explicit runtime") < 0; }
        """)
        source = ("-x", "c", "main.c")
        config = """
            [environment]
            environment = "freestanding"
            stdlib = "cephyr"
            startup = true
            libraries = true
        """
        self.write("Cephyr.toml", config)
        self.invoke("--target=x86_64-linux-gnu", "-o", "explicit-runtime",
                    inputs=source)
        self.assertTrue((self.work / "explicit-runtime").read_bytes()
                        .startswith(b"\x7fELF"))
        # With the default freestanding fields (stdlib none, no startup or
        # libraries) the same program has no entry point or libc.
        self.write("Cephyr.toml", 'environment = "freestanding"\n')
        self.invoke("--target=x86_64-linux-gnu", "-o", "no-runtime",
                    inputs=source, ok=False)

    def test_triple_lua_environment(self):
        self.assertEqual(self.environment("--target=riscv64-unknown-elf"),
                         "freestanding")
        self.assertEqual(self.environment("--target=x86_64-linux-gnu"),
                         "hosted")

        # A custom triple script proves the Lua field itself drives the
        # environment rather than os = "none" or the built-in default.
        self.write("bank/envtriple-none-elf.lua", """
            return {
                triple = "envtriple-none-elf",
                architecture = "RISCV64IM",
                abi = "LP64",
                os = "none",
                specification = "@archon/stdspec/riscv/rv64im.arch",
                assembler = { "ar" },
                linker = { "ld" },
                archiver = { "ar" },
                assemble_flags = {},
                link_flags = {},
            }
        """)
        self.write("bank/envtriple-free-elf.lua", """
            return {
                triple = "envtriple-free-elf",
                architecture = "RISCV64IM",
                abi = "LP64",
                os = "none",
                hosted = false,
                specification = "@archon/stdspec/riscv/rv64im.arch",
                assembler = { "ar" },
                linker = { "ld" },
                archiver = { "ar" },
                assemble_flags = {},
                link_flags = {},
            }
        """)
        config = """
            [paths]
            triple_dir = "bank"
        """
        self.assertEqual(self.environment("--target=envtriple-none-elf",
                                          config=config), "hosted")
        self.assertEqual(self.environment("--target=envtriple-free-elf",
                                          config=config), "freestanding")

    def test_toml_global_environment_forms(self):
        for config in (
            'environment = "freestanding"\n',
            '[environment]\nenvironment = "freestanding"\n',
            '[environment]\nmode = "freestanding"\n',
            '[environment]\nhosted = false\n',
        ):
            with self.subTest(config=config):
                self.assertEqual(self.environment(config=config), "freestanding")
        for config in (
            '[environment]\nenvironment = "hosted"\n',
            '[environment]\nhosted = true\n',
        ):
            with self.subTest(config=config):
                self.assertEqual(self.environment(config=config), "hosted")

    def test_triple_specific_toml_wins_over_cli(self):
        config = """
            environment = "hosted"
            [triples."riscv64-unknown-elf"]
            environment = "freestanding"
        """
        self.assertEqual(
            self.environment("--target=riscv64-unknown-elf",
                             "--environment=hosted", config=config),
            "freestanding",
        )
        self.assertEqual(
            self.environment("--target=riscv64-unknown-elf", config=config),
            "freestanding",
        )
        # Another triple is unaffected by the entry above.
        self.assertEqual(
            self.environment("--target=x86_64-linux-gnu",
                             "--environment=hosted", config=config),
            "hosted",
        )
        # The reverse direction: a triple-specific hosted entry beats a CLI
        # freestanding selection and a global freestanding selection.
        config = """
            environment = "freestanding"
            [triples."x86_64-linux-gnu"]
            mode = "hosted"
        """
        self.assertEqual(
            self.environment("--target=x86_64-linux-gnu", "--freestanding",
                             config=config),
            "hosted",
        )
        self.assertEqual(
            self.environment("--target=x86_64-linux-gnu", "-ffreestanding",
                             config=config),
            "hosted",
        )

    def test_triple_specific_toml_fields_override_one_by_one(self):
        # include_mode is a per-field override, not a whole-environment switch.
        config = """
            environment = "freestanding"
            [triples."x86_64-linux-gnu"]
            include_mode = "default"
            stdlib = "cephyr"
        """
        self.write("Cephyr.toml", config)
        self.write("stdio.c", "#include <stdio.h>\nint hosted_header_visible;\n")
        source = ("-x", "c", "stdio.c")
        result = self.invoke("--target=x86_64-linux-gnu", "-E", "-P",
                             inputs=source)
        self.assertIn("hosted_header_visible", result.stdout)
        # The macro remains freestanding: only the named field was overridden.
        self.assertEqual(self.environment("--target=x86_64-linux-gnu"),
                         "freestanding")

    def test_invalid_and_conflicting_settings_are_rejected(self):
        self.write("Cephyr.toml", "[environment]\nunknown_key = 1\n")
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.config.unknown-key", result.stderr)
        self.assertIn("environment.unknown_key", result.stderr)

        self.write("Cephyr.toml", """
            [triples."x86_64-linux-gnu"]
            unknown_key = 1
        """)
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.config.unknown-key", result.stderr)
        self.assertIn('triples."x86_64-linux-gnu".unknown_key', result.stderr)

        self.write("Cephyr.toml", """
            [environment]
            environment = "freestanding"
            hosted = true
        """)
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.environment.conflict", result.stderr)

        self.write("Cephyr.toml", """
            [preprocess]
            hosted = false
            [environment]
            mode = "hosted"
        """)
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.environment.conflict", result.stderr)

        self.write("Cephyr.toml", '[environment]\ninclude_mode = "bogus"\n')
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.config.value", result.stderr)

        self.write("Cephyr.toml", '[triples."notatriple"]\nmode = "hosted"\n')
        result = self.invoke("-E", ok=False)
        self.assertIn("cephyr.config.value", result.stderr)

        (self.work / "Cephyr.toml").unlink()
        result = self.invoke("--environment=bogus", "-E", ok=False)
        self.assertIn("cephyr.option", result.stderr)
        result = self.invoke("--stdlib=bogus", "-E", ok=False)
        self.assertIn("cephyr.option", result.stderr)
        result = self.invoke("-ffreestanding", "-fhosted", "-E", ok=False)
        self.assertIn("cephyr.environment.conflict", result.stderr)

    def test_triple_lua_invalid_environment_fields_are_schema_errors(self):
        self.write("bank/envtriple-bad-elf.lua", """
            return {
                triple = "envtriple-bad-elf",
                architecture = "RISCV64IM",
                abi = "LP64",
                os = "none",
                environment = "sometimes",
                specification = "@archon/stdspec/riscv/rv64im.arch",
                assembler = { "ar" },
                linker = { "ld" },
                archiver = { "ar" },
                assemble_flags = {},
                link_flags = {},
            }
        """)
        self.write("Cephyr.toml", '[paths]\ntriple_dir = "bank"\n')
        result = self.invoke("--target=envtriple-bad-elf", "-E", ok=False)
        self.assertIn("cephyr.target.schema", result.stderr)
        self.assertIn("target setting 'environment'", result.stderr)


if __name__ == "__main__":
    import sys
    CEPHYR = str(Path(sys.argv.pop(1)).resolve())
    unittest.main()
