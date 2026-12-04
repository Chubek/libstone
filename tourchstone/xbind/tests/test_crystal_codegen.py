#!/usr/bin/env python3
"""Verify Crystal XBind declarations by compiling and calling real C code."""
from __future__ import annotations

import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(*args):
    return subprocess.run([str(arg) for arg in args], capture_output=True, text=True, timeout=120)


class CrystalCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-crystal-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def write(self, name, text):
        path = self.path / name
        path.write_text(text, encoding="utf-8")
        return path

    def spec(self, fields):
        return self.write("fixture.xbind", 'local x = require("lxbind")\n'
                          'return x.library{name="edge_fixture",' + fields + '}\n')

    def check_headers(self, spec):
        if sys.platform == "win32":
            self.skipTest("C++ compiler flags in this test require a POSIX platform")
        check = self.write("check.cpp", self.good(run(ARGS.cli, "--emit-check", spec)))
        return run(ARGS.cxx, "-std=c++20", "-fsyntax-only", "-I", spec.parent, check)

    def binding(self, spec):
        text = self.good(run(ARGS.cli, "--emit-crystal", spec))
        self.assertEqual(text, self.good(run(ARGS.cli, "--emit-crystal", spec)))
        return text

    def execute(self, spec, source, main):
        self.good(self.check_headers(spec))
        self.write("bindings.cr", self.binding(spec))
        if not CRYSTAL:
            self.skipTest("Crystal SDK is unavailable")
        native = self.path / "native.o"
        self.good(run(ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c", source, "-o", native))
        exe = self.path / "consumer"
        main_path = self.write("main.cr", 'require "./bindings"\n' + main)
        self.good(run(CRYSTAL, "build", main_path, "--link-flags", shlex.quote(str(native)), "-o", exe))
        self.good(run(exe))

    def test_hello(self):
        hello = ARGS.root / "examples/hello"
        self.execute(hello / "hello.xbind", hello / "hello.c", '''
raise "sum" unless LibHello.hello_add(-3, 5) == 2
raise "scale" unless LibHello.hello_scale(1.25, 4.0) == 5.0
name = "xbind"
raise "greet" unless String.new(LibHello.hello_greet(name.to_unsafe)) == name
raise "null input" unless String.new(LibHello.hello_greet(Pointer(LibC::Char).null)) == "world"
''')

    def test_bool_raw_pointers_keyword_aliases_and_overrides(self):
        self.write("edge.h", '''#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#define EDGE_BOOL bool
#else
#define EDGE_BOOL _Bool
#endif
typedef struct handle handle;
EDGE_BOOL flip(EDGE_BOOL type);
size_t sum(const unsigned char *data, size_t len);
char *write_byte(char *p);
const handle *get_handle(void);
void observe(const handle *p);
uint64_t echo(uint64_t value);
int deref(const int * const *p);
int end(int p);
int xbind_end(void);
int Upper(void);
#undef EDGE_BOOL
#ifdef __cplusplus
}
#endif
''')
        source = self.write("edge.c", '''#include "edge.h"
#include <stdlib.h>
struct handle { int value; };
static const handle valid = {42};
_Bool flip(_Bool type) { return !type; }
size_t sum(const unsigned char *data, size_t len) {
    size_t result = 0;
    for (size_t i = 0; i < len; ++i) result += data[i];
    return result;
}
char *write_byte(char *p) { *p = 'a'; return p; }
const handle *get_handle(void) { return &valid; }
void observe(const handle *p) { if (p && p != &valid) abort(); }
uint64_t echo(uint64_t value) { return value; }
int deref(const int * const *p) { return **p; }
int end(int p) { return p + 1; }
int xbind_end(void) { return 7; }
int Upper(void) { return 8; }
''')
        spec = self.spec('''headers={"edge.h"},
targets={x.target("Crystal",{lib="NativeEdge",typedefs={x.typedef("int","LibC::Int")}})},
typedefs={x.typedef("int","must_not_win"),x.typedef("const handle *","opaque"),
          x.typedef("uint64_t","UInt64"),x.typedef("const int * const *","Pointer(Pointer(LibC::Int))")},
functions={
  x.func("flip",{returns="_Bool",params={x.param("type","_Bool")}}),
  x.func("sum",{returns="size_t",params={x.param("data","unsigned char const*"), x.param("len","size_t")}}),
  x.func("write_byte",{returns="char *",params={x.param("p","char *")}}),
  x.func("get_handle",{returns="const handle *"}),
  x.func("observe",{params={x.param("p","const handle *",{nullable=true})}}),
  x.func("echo",{returns="uint64_t",params={x.param("value","uint64_t")}}),
  x.func("deref",{returns="int",params={x.param("p","const int * const *")}}),
  x.func("end",{returns="int",params={x.param("p","int")}}),
  x.func("xbind_end",{returns="int"}),x.func("Upper",{returns="int"}),
}''')
        self.execute(spec, source, '''
raise "bool" unless !NativeEdge.flip(true) && NativeEdge.flip(false)
data = Bytes[97, 0, 255]
raise "sum" unless NativeEdge.sum(data.to_unsafe, LibC::SizeT.new(data.size)) == 352
raise "null buffer" unless NativeEdge.sum(Pointer(UInt8).null, LibC::SizeT.new(0)) == 0
byte = 0_u8
raise "mutable buffer" unless NativeEdge.write_byte(pointerof(byte)).value == 97_u8 && byte == 97_u8
handle = NativeEdge.get_handle
raise "null handle" if handle.null?
NativeEdge.observe(handle)
NativeEdge.observe(Pointer(Void).null)
raise "wide integer" unless NativeEdge.echo(UInt64::MAX) == UInt64::MAX
value = 43
ptr = pointerof(value)
raise "pointer levels" unless NativeEdge.deref(pointerof(ptr)) == value
raise "keyword alias collision" unless NativeEdge.xbind_xbind_end(42) == 43 && NativeEdge.xbind_end == 7
raise "uppercase alias" unless NativeEdge.xbind_Upper == 8
''')

    def test_header_verification_catches_signature_mismatch(self):
        self.write("wrong.h", 'extern "C" double wrong(void);\n')
        spec = self.spec('headers={"wrong.h"},targets={x.target("Crystal")},'
                         'functions={x.func("wrong",{returns="int"})}')
        self.assertIn("lib LibEdgeFixture\n", self.binding(spec))
        result = self.check_headers(spec)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("XBind signature mismatch: wrong", result.stderr)

    def test_unsupported_specs_have_no_output(self):
        cases = [
            ('targets={x.target("Rust")},functions={x.func("f")}', "does not select Crystal"),
            ('targets={x.target("Crystal")},functions={}', "inventory-only"),
            ('targets={x.target("Crystal")},functions={x.func("f",{symbol="other"})}', "binary symbol overrides"),
            ('targets={x.target("Crystal",{abi="stdcall"})},functions={x.func("f")}', "require the C ABI"),
            ('targets={x.target("Crystal",{lib="lowercase"})},functions={x.func("f")}', "invalid Crystal lib"),
            ('targets={x.target("Crystal")},functions={x.func("f",{returns="unmapped_t"})}', "unmapped Crystal"),
            ('targets={x.target("Crystal")},functions={x.func("f",{returns="enum status"})},'
             'typedefs={x.typedef("enum status","UInt32")}', "unsupported Crystal C ABI type"),
            ('targets={x.target("Crystal")},functions={x.func("f",{returns="char"})},'
             'typedefs={x.typedef("char","LibC::Char")}', "unsupported Crystal C ABI type"),
            ('targets={x.target("Crystal")},functions={x.func("f",{returns="int"})},'
             'typedefs={x.typedef("int","Float32")}', "unsupported Crystal native type mapping"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                result = run(ARGS.cli, "--emit-crystal", self.spec('headers={"test.h"},' + fields))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        result = run(ARGS.cli, "--emit-crystal", self.spec('targets={x.target("Crystal")},functions={x.func("f")}'))
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "")
        self.assertIn("require C headers for --emit-check", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "cli", "cc", "cxx", "work"):
        parser.add_argument("--" + name, required=True, type=Path)
    ARGS = parser.parse_args()
    ARGS.root, ARGS.cli, ARGS.work = (path.resolve() for path in (ARGS.root, ARGS.cli, ARGS.work))
    CRYSTAL = shutil.which("crystal")
    unittest.main(argv=[sys.argv[0]], verbosity=2)
