#!/usr/bin/env python3
"""Verify C signatures and execute generated Free Pascal units against C objects."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(*args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=60, **kwargs)


class PascalCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-pascal-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def write(self, name, content):
        path = self.path / name
        path.write_text(content, encoding="utf-8")
        return path

    def spec(self, fields):
        return self.write("test.xbind", 'local x = require("lxbind")\n'
                          'return x.library{name="test",' + fields + '}\n')

    def emit(self, spec):
        return run(ARGS.cli, "--emit-pascal", spec)

    def check_headers(self, spec):
        if sys.platform == "win32":
            self.skipTest("C++ compiler flags in this test require a POSIX platform")
        check = self.write("check.cpp", self.good(run(ARGS.cli, "--emit-check", spec)))
        return run(ARGS.cxx, "-std=c++20", "-fsyntax-only", "-I", spec.parent, check)

    def execute(self, spec, unit, source, consumer):
        if not FPC:
            self.skipTest("Free Pascal SDK is unavailable")
        self.good(self.check_headers(spec))
        unit_source = self.good(self.emit(spec))
        self.assertEqual(unit_source, self.good(self.emit(spec)))
        self.write(unit + ".pas", unit_source)
        self.good(run(ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c",
                      source, "-o", self.path / "native.o"))
        self.write("consumer.pas", consumer)
        self.good(run(FPC, "-Fu.", "-FE.", "-FU.", "-knative.o", "consumer.pas", cwd=self.path))
        self.good(run(self.path / "consumer", cwd=self.path))

    def test_hello(self):
        hello = ARGS.root / "examples/hello"
        self.execute(hello / "hello.xbind", "hello", hello / "hello.c", '''
program consumer;
{$mode delphi}{$H+}
uses hello;
var name: AnsiString = 'xbind';
begin
  if hello_add(-3, 5) <> 2 then Halt(1);
  if hello_scale(1.25, 4) <> 5 then Halt(2);
  if AnsiString(hello_greet(PAnsiChar(name))) <> name then Halt(3);
  if AnsiString(hello_greet(nil)) <> 'world' then Halt(4);
end.
''')

    def test_dogfooding(self):
        self.execute(ARGS.root / "Dogfooding.xbind", "dogfooding", ARGS.root / "xbind.c", '''
program consumer;
{$mode objfpc}{$H+}
{$linklib c}
uses ctypes, dogfooding;
begin
  if AnsiString(xbind_status_string(0)) <> 'ok' then Halt(1);
  if xbind_target_count = 0 then Halt(2);
  if xbind_find_target('Pascal') = nil then Halt(3);
  if xbind_target_at(High(csize_t)) <> nil then Halt(4);
end.
''')

    def test_c_abi_aliases_pointers_and_pascal_identifiers(self):
        self.write("edge.h", '''#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef size_t count_t;
typedef struct handle handle;
bool flip(bool value);
count_t EchoCount(count_t value);
uint64_t echo_u64(uint64_t value);
size_t count_bytes(const unsigned char *data, size_t count);
char *mutate(char *data);
const handle *get_handle(void);
void observe(const handle *value);
int type(void);
int arg0(int value);
int ctypes(void);
#ifdef __cplusplus
}
#endif
''')
        source = self.write("edge.c", '''#include "edge.h"
struct handle { int value; };
static const handle valid = {42};
static int observed;
bool flip(bool value) { return !value; }
count_t EchoCount(count_t value) { return value; }
uint64_t echo_u64(uint64_t value) { return value; }
size_t count_bytes(const unsigned char *data, size_t count) {
    size_t sum = 0;
    for (size_t i = 0; i < count; ++i) sum += data[i];
    return sum;
}
char *mutate(char *data) { *data = 'X'; return data; }
const handle *get_handle(void) { return &valid; }
void observe(const handle *value) { observed = value ? value->value : 0; }
int type(void) { return observed; }
int arg0(int value) { return -value; }
int ctypes(void) { return 7; }
''')
        spec = self.spec('''headers={"edge.h"},
targets={x.target("Pascal",{unit="Edge_Bindings",typedefs={
  x.typedef("count_t","csize_t"),
}})},
typedefs={x.typedef("count_t","unsupported"),x.typedef("const handle *","opaque",{ownership="borrowed"})},
functions={
  x.func("flip",{returns="_Bool",params={x.param("type","bool")}}),
  x.func("EchoCount",{returns="count_t",params={x.param("value","count_t")}}),
  x.func("echo_u64",{returns="uint64_t",params={x.param("value","uint64_t")}}),
  x.func("count_bytes",{returns="size_t",params={
    x.param("data","unsigned char const*"),x.param("length","size_t"),
  }}),
  x.func("mutate",{returns="char *",params={x.param("data","char *")}}),
  x.func("get_handle",{returns="const handle *"}),
  x.func("observe",{params={x.param("handle","const handle *",{nullable=true})}}),
  x.func("type",{returns="int"}),
  x.func("arg0",{returns="int",params={x.param("value","int")}}),
  x.func("ctypes",{returns="int"}),
}''')
        self.execute(spec, "edge_bindings", source, '''
program consumer;
{$mode objfpc}{$H+}
uses ctypes, edge_bindings;
var
  payload: array[0..2] of Byte = (97, 0, 255);
  writable: array[0..1] of AnsiChar = ('a', #0);
  handle: Pointer;
begin
  if flip(True) or not flip(False) then Halt(1);
  if EchoCount(High(csize_t)) <> High(csize_t) then Halt(2);
  if echo_u64(High(QWord)) <> High(QWord) then Halt(3);
  if count_bytes(@payload[0], Length(payload)) <> 352 then Halt(4);
  if count_bytes(nil, 0) <> 0 then Halt(5);
  if (mutate(@writable[0]) <> @writable[0]) or (writable[0] <> 'X') then Halt(6);
  handle := get_handle;
  if handle = nil then Halt(7);
  observe(handle);
  if &type <> 42 then Halt(8);
  observe(nil);
  if &type <> 0 then Halt(9);
  if arg0(-5) <> 5 then Halt(10);
  if xbind_ctypes <> 7 then Halt(11);
end.
''')

    def test_companion_check_rejects_mismatched_declaration(self):
        self.write("wrong.h", 'extern "C" double wrong(int);\n')
        spec = self.spec('headers={"wrong.h"},targets={x.target("Pascal")},functions={'
                         'x.func("wrong",{returns="int",params={x.param("value","int")}})}')
        self.assertIn("unit test;", self.good(self.emit(spec)))
        checked = self.check_headers(spec)
        self.assertNotEqual(checked.returncode, 0)
        self.assertIn("XBind signature mismatch: wrong", checked.stderr)

    def test_unsupported_outputs_are_empty(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("f")}', "does not select Pascal"),
            ('targets={x.target("Pascal")}', "inventory-only"),
            ('targets={x.target("Pascal",{unit="begin"})},functions={x.func("f")}', "invalid Pascal unit"),
            ('targets={x.target("Pascal",{unit="System"})},functions={x.func("f")}', "invalid Pascal unit"),
            ('targets={x.target("Pascal",{unit="bad-name"})},functions={x.func("f")}', "invalid Pascal unit"),
            ('functions={x.func("f",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("f",{calling_convention="stdcall"})}', "require the C ABI"),
            ('functions={x.func("f"),x.func("F")}', "case-insensitive"),
            ('functions={x.func("f",{returns="unknown_t"})}', "unmapped Pascal type"),
            ('typedefs={x.typedef("int","cdouble")},functions={x.func("f",{returns="int"})}',
             "unsupported Pascal native type mapping"),
            ('typedefs={x.typedef("struct payload","cint")},functions={x.func("f",{returns="struct payload"})}',
             "unsupported Pascal native type mapping"),
            ('functions={x.func("f",{returns="void *",ownership="owned"})}', "unsupported Pascal ownership"),
            ('functions={x.func("f",{returns="char *",ownership="out_string"})}', "out-buffer"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                targets = "" if fields.startswith("targets=") else 'targets={x.target("Pascal")},'
                result = self.emit(self.spec('headers={"test.h"},' + targets + fields))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        missing_headers = self.emit(self.spec('targets={x.target("Pascal")},functions={x.func("f")}'))
        self.assertNotEqual(missing_headers.returncode, 0)
        self.assertEqual(missing_headers.stdout, "")
        self.assertIn("require C headers for --emit-check", missing_headers.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "cli", "cc", "cxx", "work"):
        parser.add_argument("--" + name, required=True)
    parser.add_argument("--fpc")
    ARGS, remaining = parser.parse_known_args()
    ARGS.root, ARGS.cli, ARGS.work = (Path(path).resolve() for path in (ARGS.root, ARGS.cli, ARGS.work))
    FPC = ARGS.fpc or shutil.which("fpc")
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)
