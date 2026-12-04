#!/usr/bin/env python3
"""Build and load native XBind Node-API addons without a package manager."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(*args, **kwargs):
    return subprocess.run([str(arg) for arg in args], capture_output=True, text=True, timeout=60, **kwargs)


class NodeJSCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-nodejs-", dir=ARGS.work)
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
                          'return x.library{name="fixture",' + fields + '}\n')

    def check_headers(self, spec):
        check = self.write("check.cpp", self.good(run(ARGS.cli, "--emit-check", spec)))
        return run(ARGS.cxx, "-std=c++20", "-fsyntax-only", "-I", spec.parent, check)

    def binding(self, spec):
        text = self.good(run(ARGS.cli, "--emit-nodejs", spec))
        self.assertEqual(text, self.good(run(ARGS.cli, "--emit-nodejs", spec)))
        return text

    def execute(self, spec, addon, source, main):
        self.good(self.check_headers(spec))
        text = self.binding(spec)
        self.assertIn(f"NAPI_MODULE({addon}, xb_init)", text)
        binding = self.write("addon.cpp", text)
        if not NODE:
            self.skipTest("node is unavailable")
        prefix = Path(self.good(run(NODE, "-p", "process.execPath")).strip()).parent.parent
        candidates = [prefix / "include/node", Path("/usr/include/node"),
                      Path("/usr/include/nodejs/src"), Path("/usr/local/include/node")]
        if os.environ.get("NODE_INCLUDE_DIR"):
            candidates.insert(0, Path(os.environ["NODE_INCLUDE_DIR"]))
        include = next((path for path in candidates if (path / "node_api.h").is_file() and
                        (path / "js_native_api.h").is_file()), None)
        if include is None:
            self.skipTest("Node-API headers are unavailable")
        native = self.path / "native.o"
        self.good(run(ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC",
                      "-c", source, "-o", native))
        link_flags = ["-undefined", "dynamic_lookup"] if sys.platform == "darwin" else []
        self.good(run(ARGS.cxx, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fPIC", "-shared",
                      "-I", spec.parent, "-isystem", include, binding, native, *link_flags,
                      "-o", self.path / f"{addon}.node"))
        self.good(run(NODE, self.write("main.cjs", main), cwd=self.path))

    def test_hello(self):
        hello = ARGS.root / "examples/hello"
        self.execute(hello / "hello.xbind", "hello", hello / "hello.c", r'''
const assert = require("node:assert/strict");
const {hello_add: add, hello_scale: scale, hello_greet: greet} = require("./hello.node");
assert.equal(add(-3, 5), 2);
assert.equal(scale(1.25, 4), 5);
assert.equal(greet("λ"), "λ");
assert.equal(greet(""), "");
assert.equal(greet(null), "world");
assert.throws(() => add("2", 3), TypeError);
assert.throws(() => add(2.5, 3), RangeError);
assert.throws(() => add(2 ** 31, 0), RangeError);
assert.throws(() => add(0), TypeError);
assert.throws(() => add(0, 0, 0), TypeError);
assert.throws(() => greet("name\0suffix"), TypeError);
assert.throws(() => greet(undefined), TypeError);
assert.throws(() => greet({toString() { throw new Error("must not coerce") }}), TypeError);
''')

    def test_bigint_boolean_float_and_verified_opaque_handles(self):
        self.write("edge.h", '''#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#define EDGE_BOOL bool
#else
#define EDGE_BOOL _Bool
#endif
typedef struct handle handle;
typedef int edge_int;
edge_int same(edge_int v);
EDGE_BOOL flip(EDGE_BOOL v);
float single(float v);
size_t count(size_t v);
const handle *get_handle(void);
handle *get_mutable_handle(void);
const handle *no_handle(void);
int inspect(const handle *p);
void observe(const handle *p);
const char *choose(const char *a, const char *b);
char *constructor(void);
#undef EDGE_BOOL
#ifdef __cplusplus
}
#endif
''')
        source = self.write("edge.c", '''#include "edge.h"
#include <stdlib.h>
struct handle { int value; };
static handle sample = {42};
edge_int same(edge_int v) { return v; }
_Bool flip(_Bool v) { return !v; }
float single(float v) { return v; }
size_t count(size_t v) { return v; }
const handle *get_handle(void) { return &sample; }
handle *get_mutable_handle(void) { return &sample; }
const handle *no_handle(void) { return NULL; }
int inspect(const handle *p) { return p->value; }
void observe(const handle *p) { if (p && p != &sample) abort(); }
const char *choose(const char *a, const char *b) { return a[0] ? b : NULL; }
char *constructor(void) { static char result[] = "name collision"; return result; }
''')
        spec = self.spec('''headers={"edge.h"},
targets={x.target("NodeJS",{addon="edge_addon",typedefs={x.typedef("edge_int","int")}})},
typedefs={x.typedef("edge_int","must_not_win"),
          x.typedef("const handle *","opaque",{ownership="borrowed"}),
          x.typedef("handle *","External",{ownership="opaque"})},
functions={
  x.func("same",{returns="edge_int",params={x.param("v","edge_int")}}),
  x.func("flip",{returns="_Bool",params={x.param("v","_Bool")}}),
  x.func("single",{returns="float",params={x.param("v","float")}}),
  x.func("count",{returns="size_t",params={x.param("v","size_t")}}),
  x.func("get_handle",{returns="const handle *"}),
  x.func("get_mutable_handle",{returns="handle *"}),
  x.func("no_handle",{returns="const handle *"}),
  x.func("inspect",{returns="int",params={x.param("p","const handle *")}}),
  x.func("observe",{params={x.param("p","const handle *",{nullable=true})}}),
  x.func("choose",{returns="const char *",params={x.param("a","const char*"),x.param("b","char const *")}}),
  x.func("constructor",{returns="char *"}),
}''')
        self.execute(spec, "edge_addon", source, '''
const assert = require("node:assert/strict");
const {types} = require("node:util");
const edge = require("./edge_addon.node");
assert.equal(edge.same(-7), -7);
assert.equal(edge.flip(false), true);
assert.throws(() => edge.flip(1), TypeError);
assert.equal(edge.single(1.25), 1.25);
assert.equal(edge.single(Infinity), Infinity);
assert.throws(() => edge.single(Number.MAX_VALUE), RangeError);
assert.equal(edge.count(4n), 4n);
assert.throws(() => edge.count(4), TypeError);
assert.throws(() => edge.count(-1n), RangeError);
assert.throws(() => edge.count(1n << 64n), RangeError);
const handle = edge.get_handle();
assert.equal(types.isExternal(handle), true);
assert.equal(edge.inspect(handle), 42);
assert.equal(edge.observe(handle), undefined);
assert.equal(edge.observe(null), undefined);
assert.equal(edge.no_handle(), null);
assert.throws(() => edge.inspect(null), TypeError);
assert.throws(() => edge.inspect({}), TypeError);
assert.throws(() => edge.inspect(edge.get_mutable_handle()), TypeError);
assert.equal(edge.choose("first", "second"), "second");
assert.equal(edge.choose("", "second"), null);
assert.equal(edge.constructor(), "name collision");
''')

    def test_header_verification_catches_signature_mismatch(self):
        self.write("wrong.h", 'extern "C" double wrong(void);\n')
        spec = self.spec('headers={"wrong.h"},targets={x.target("NodeJS")},'
                         'functions={x.func("wrong",{returns="int"})}')
        self.assertIn("NAPI_MODULE(fixture, xb_init)", self.binding(spec))
        result = self.check_headers(spec)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("XBind signature mismatch: wrong", result.stderr)

    def test_unsupported_specs_have_no_output(self):
        cases = [
            ('targets={x.target("Rust")},functions={x.func("f")}', "does not select NodeJS"),
            ('targets={x.target("NodeJS")},functions={}', "inventory-only"),
            ('targets={x.target("NodeJS")},functions={x.func("f",{symbol="other"})}', "binary symbol overrides"),
            ('targets={x.target("NodeJS",{abi="stdcall"})},functions={x.func("f")}', "require the C ABI"),
            ('targets={x.target("NodeJS",{addon="bad/name"})},functions={x.func("f")}', "invalid NodeJS addon name"),
            ('targets={x.target("NodeJS")},functions={x.func("good"),x.func("f",{returns="unmapped_t"})}',
             "unmapped NodeJS"),
            ('targets={x.target("NodeJS")},functions={x.func("f",{returns="char *",ownership="out_string"})}',
             "out-buffer"),
            ('targets={x.target("NodeJS")},functions={x.func("f",{params={x.param("p","char *")}})}',
             "strings require borrowed"),
            ('targets={x.target("NodeJS")},functions={x.func("f",{returns="const unsigned char *"})}',
             "pointer-length contract"),
            ('targets={x.target("NodeJS")},functions={x.func("f",{returns="void *",ownership="owned"})}',
             "borrowed or unmanaged"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                result = run(ARGS.cli, "--emit-nodejs", self.spec('headers={"test.h"},' + fields))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "cli", "cc", "cxx", "work"):
        parser.add_argument("--" + name, required=True, type=Path)
    ARGS = parser.parse_args()
    ARGS.root, ARGS.cli, ARGS.work = (path.resolve() for path in (ARGS.root, ARGS.cli, ARGS.work))
    NODE = shutil.which("node")
    unittest.main(argv=[sys.argv[0]], verbosity=2)
