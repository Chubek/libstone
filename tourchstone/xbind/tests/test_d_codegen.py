#!/usr/bin/env python3
"""Verify C signatures and execute XBind's generated D modules against C objects."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(*args, **kwargs):
    return subprocess.run([str(arg) for arg in args], capture_output=True, text=True,
                          timeout=60, **kwargs)


class DCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-d-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def write(self, name, text):
        path = self.path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    def spec(self, fields):
        return self.write("fixture.xbind", 'local x = require("lxbind")\n'
                          'return x.library{name="fixture",' + fields + '}\n')

    def emit(self, spec):
        return run(ARGS.cli, "--emit-d", spec)

    def check_headers(self, spec):
        check = self.write("check.cpp", self.good(run(ARGS.cli, "--emit-check", spec)))
        return run(ARGS.cxx, "-std=c++20", "-fsyntax-only", "-I", spec.parent, check)

    def execute(self, spec, module, source, consumer):
        if not COMPILERS:
            self.skipTest("no D compiler found (dmd, ldc2, or gdc)")
        self.good(self.check_headers(spec))
        generated = self.good(self.emit(spec))
        self.assertEqual(generated, self.good(self.emit(spec)))
        bindings = self.write(module.replace(".", "/") + ".d", generated)
        obj = self.path / "native.o"
        self.good(run(ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c", source, "-o", obj))
        main = self.write("consumer.d", consumer)
        for driver, compiler in COMPILERS.items():
            with self.subTest(compiler=driver):
                exe = self.path / f"consumer-{driver}"
                output = ["-o", exe] if driver == "gdc" else [f"-of={exe}"]
                self.good(run(compiler, f"-I{self.path}", main, bindings, obj, *output, cwd=self.path))
                self.good(run(exe, cwd=self.path))

    def test_hello(self):
        hello = ARGS.root / "examples/hello"
        self.execute(hello / "hello.xbind", "hello", hello / "hello.c", '''
import hello;
import core.stdc.string : strcmp;

void main() {
    assert(hello_add(-3, 5) == 2);
    assert(hello_scale(1.25, 4) == 5);
    const(char)* name = "xbind";
    assert(hello_greet(name) == name);
    assert(strcmp(hello_greet(null), "world") == 0);
}
''')

    def test_dogfooding(self):
        self.execute(ARGS.root / "Dogfooding.xbind", "dogfooding", ARGS.root / "xbind.c", '''
import dogfooding;
import core.stdc.string : strcmp;

void main() {
    assert(strcmp(xbind_status_string(0), "ok") == 0);
    assert(xbind_target_count() > 0);
    assert(xbind_find_target("D") !is null);
    assert(xbind_target_at(size_t.max) is null);
}
''')

    def test_abi_pointers_module_and_symbol_names(self):
        self.write("edge.h", '''#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef size_t count_t;
typedef struct handle handle;
count_t echo_count(count_t value);
uint64_t echo_u64(uint64_t value);
long echo_long(long value);
bool flip(bool value);
size_t count_bytes(const unsigned char *data, size_t count);
char *mutate(char *data);
const handle *get_handle(void);
void observe(const handle *value);
int version(void);
int xbind_version(void);
int edge(void);
#ifdef __cplusplus
}
#endif
''')
        source = self.write("edge.c", '''#include "edge.h"
struct handle { int value; };
static const handle valid = {42};
static int observed;
count_t echo_count(count_t value) { return value; }
uint64_t echo_u64(uint64_t value) { return value; }
long echo_long(long value) { return value; }
bool flip(bool value) { return !value; }
size_t count_bytes(const unsigned char *data, size_t count) {
    size_t sum = 0;
    for (size_t i = 0; i < count; ++i) sum += data[i];
    return sum;
}
char *mutate(char *data) { *data = 'X'; return data; }
const handle *get_handle(void) { return &valid; }
void observe(const handle *value) { observed = value ? value->value : 0; }
int version(void) { return observed; }
int xbind_version(void) { return 7; }
int edge(void) { return 8; }
''')
        spec = self.spec('''headers={"edge.h"},
targets={x.target("D",{module="pkg.edge",typedefs={
  x.typedef("count_t","size_t"), x.typedef("int","int"),
}})},
typedefs={
  x.typedef("count_t","unsupported"), x.typedef("int","unsupported"),
  x.typedef("long","c_long"), x.typedef("uint64_t","ulong"),
  x.typedef("const handle *","opaque",{ownership="borrowed"}),
},
functions={
  x.func("echo_count",{returns="count_t",params={x.param("value","count_t")}}),
  x.func("echo_u64",{returns="uint64_t",params={x.param("value","uint64_t")}}),
  x.func("echo_long",{returns="long",params={x.param("value","long")}}),
  x.func("flip",{returns="_Bool",params={x.param("version","bool")}}),
  x.func("count_bytes",{returns="size_t",params={
    x.param("data","unsigned char const*"), x.param("length","size_t"),
  }}),
  x.func("mutate",{returns="char *",params={x.param("data","char *")}}),
  x.func("get_handle",{returns="const handle *"}),
  x.func("observe",{params={x.param("handle","const handle *",{nullable=true})}}),
  x.func("version",{returns="int"}),
  x.func("xbind_version",{returns="int"}),
  x.func("edge",{returns="int"}),
}''')
        self.execute(spec, "pkg.edge", source, '''
import pkg.edge;
import core.stdc.config : c_long;

void main() {
    ubyte[3] payload = [97, 0, 255];
    char[2] writable = ['a', '\\0'];
    assert(echo_count(size_t.max) == size_t.max);
    assert(echo_u64(ulong.max) == ulong.max);
    assert(echo_long(c_long.min) == c_long.min);
    assert(!flip(true) && flip(false));
    assert(count_bytes(payload.ptr, payload.length) == 352);
    assert(count_bytes(null, 0) == 0);
    assert(mutate(writable.ptr) == writable.ptr && writable[0] == 'X');
    const(void)* handle = get_handle();
    assert(handle !is null);
    observe(handle);
    assert(xbind_xbind_version() == 42);
    observe(null);
    assert(xbind_xbind_version() == 0);
    assert(xbind_version() == 7 && xbind_edge() == 8);
}
''')

    def test_companion_check_rejects_mismatched_declaration(self):
        self.write("wrong.h", 'extern "C" double wrong(int);\n')
        spec = self.spec('headers={"wrong.h"},targets={x.target("D")},functions={'
                         'x.func("wrong",{returns="int",params={x.param("value","int")}})}')
        self.assertIn("module fixture;", self.good(self.emit(spec)))
        checked = self.check_headers(spec)
        self.assertNotEqual(checked.returncode, 0)
        self.assertIn("XBind signature mismatch: wrong", checked.stderr)

    def test_unsupported_outputs_are_empty(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("f")}', "does not select D"),
            ('targets={x.target("D")}', "inventory-only"),
            ('targets={x.target("D",{module="pkg.version"})},functions={x.func("f")}', "invalid D module"),
            ('targets={x.target("D",{module="pkg..test"})},functions={x.func("f")}', "invalid D module"),
            ('targets={x.target("D",{abi="system"})},functions={x.func("f")}', "require the C ABI"),
            ('functions={x.func("f",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("f",{calling_convention="stdcall"})}', "require the C ABI"),
            ('functions={x.func("f",{returns="unknown_t"})}', "unmapped D type"),
            ('typedefs={x.typedef("int","double")},functions={x.func("f",{returns="int"})}',
             "unsupported D native type mapping"),
            ('typedefs={x.typedef("struct payload","int")},functions={x.func("f",{returns="struct payload"})}',
             "unsupported D native type mapping"),
            ('functions={x.func("f",{returns="void *",ownership="owned"})}', "unsupported D ownership"),
            ('functions={x.func("f",{returns="char *",ownership="out_string"})}', "out-buffer"),
            ('typedefs={x.typedef("char **","opaque",{ownership="out_string"})},'
             'functions={x.func("f",{returns="char **"})}', "out-buffer"),
            ('typedefs={x.typedef("char **","opaque")},functions={x.func("f",{returns="char **"})}',
             "unsupported D C ABI type"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                targets = "" if fields.startswith("targets=") else 'targets={x.target("D")},'
                result = self.emit(self.spec('headers={"test.h"},' + targets + fields))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        missing_headers = self.emit(self.spec('targets={x.target("D")},functions={x.func("f")}'))
        self.assertNotEqual(missing_headers.returncode, 0)
        self.assertEqual(missing_headers.stdout, "")
        self.assertIn("require C headers for --emit-check", missing_headers.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "cli", "cc", "cxx", "work"):
        parser.add_argument("--" + name, required=True)
    ARGS, remaining = parser.parse_known_args()
    ARGS.root, ARGS.cli, ARGS.work = (Path(path).resolve() for path in (ARGS.root, ARGS.cli, ARGS.work))
    COMPILERS = {name: path for name in ("dmd", "ldc2", "gdc") if (path := shutil.which(name))}
    unittest.main(argv=[sys.argv[0], *remaining], verbosity=2)
