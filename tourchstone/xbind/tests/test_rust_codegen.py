#!/usr/bin/env python3
"""Compile checked Rust bindings and execute calls into real C implementations."""
from __future__ import annotations

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(*args):
    return subprocess.run([str(arg) for arg in args], capture_output=True, text=True, timeout=60)


class RustCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-rust-", dir=ARGS.work)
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
        if sys.platform == "win32":
            self.skipTest("C++ compiler flags in this test require a POSIX platform")
        check = self.write("check.cpp", self.good(run(ARGS.cli, "--emit-check", spec)))
        return run(ARGS.cxx, "-std=c++20", "-fsyntax-only", "-I", spec.parent, check)

    def binding(self, spec):
        text = self.good(run(ARGS.cli, "--emit-rust", spec))
        self.assertEqual(text, self.good(run(ARGS.cli, "--emit-rust", spec)))
        return text

    def execute(self, spec, crate, source, main, *, use_domrustbind=False):
        if not RUSTC:
            self.skipTest("rustc is unavailable")
        version = self.good(run(RUSTC, "--version"))
        match = re.match(r"rustc (\d+)\.(\d+)", version)
        if match and tuple(map(int, match.groups())) < (1, 82):
            self.skipTest("Rust 1.82 or newer is required for unsafe extern blocks")
        if sys.platform == "win32":
            self.skipTest("native object linker flags in this test require a POSIX platform")

        self.good(self.check_headers(spec))
        rust = self.write("bindings.rs", self.binding(spec))
        native = self.path / "native.o"
        self.good(run(ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-c", source, "-o", native))
        self.good(run(RUSTC, "--edition=2021", "--crate-type=rlib", "-Dwarnings",
                      rust, "--out-dir", self.path))
        externs = ["--extern", f"{crate}={self.path / f'lib{crate}.rlib'}"]
        if use_domrustbind:
            domrustbind = self.path / "libdomrustbind.rlib"
            self.good(run(RUSTC, "--edition=2021", "--crate-name", "domrustbind", "--crate-type=rlib",
                          ARGS.root / "dombind/domrustbind/src/lib.rs", "-o", domrustbind))
            externs += ["--extern", f"domrustbind={domrustbind}"]
        exe = self.path / "consumer"
        self.good(run(RUSTC, "--edition=2021", "-Dwarnings", *externs, "-C", f"link-arg={native}",
                      self.write("main.rs", main), "-o", exe))
        self.good(run(exe))

    def test_hello(self):
        hello = ARGS.root / "examples/hello"
        self.execute(hello / "hello.xbind", "hello_sys", hello / "hello.c", r'''
use std::ffi::{CStr, CString};

fn main() {
    let name = CString::new("xbind").unwrap();
    unsafe {
        assert_eq!(hello_sys::hello_add(-3, 5), 2);
        assert_eq!(hello_sys::hello_scale(1.25, 4.0), 5.0);
        assert_eq!(CStr::from_ptr(hello_sys::hello_greet(name.as_ptr())).to_bytes(), b"xbind");
        assert_eq!(CStr::from_ptr(hello_sys::hello_greet(std::ptr::null())).to_bytes(), b"world");
    }
}
''')

    def test_scalars_raw_buffers_handles_keywords_and_overrides(self):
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
size_t count(const unsigned char *data, size_t len);
char *write_byte(char *p);
const handle *get_handle(void);
void observe(const handle *p);
uint64_t echo(uint64_t value);
int deref(const int * const *p);
int self(int self, int xbind_self);
int xbind_self(void);
int type(void);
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
size_t count(const unsigned char *data, size_t len) {
    size_t sum = 0;
    for (size_t i = 0; i < len; ++i) sum += data[i];
    return sum;
}
char *write_byte(char *p) { *p = 'a'; return p; }
const handle *get_handle(void) { return &valid; }
void observe(const handle *p) { if (p && p != &valid) abort(); }
uint64_t echo(uint64_t value) { return value; }
int deref(const int * const *p) { return **p; }
int self(int self, int xbind_self) { return self + xbind_self; }
int xbind_self(void) { return 7; }
int type(void) { return 8; }
''')
        spec = self.spec('''headers={"edge.h"},
targets={x.target("Rust",{crate="edge_sys", typedefs={x.typedef("int","c_int")}})},
typedefs={x.typedef("int","must_not_win"), x.typedef("const handle *","opaque"),
          x.typedef("uint64_t","u64"), x.typedef("const int * const *","*const *const core::ffi::c_int")},
functions={
  x.func("flip",{returns="_Bool",params={x.param("type","_Bool")}}),
  x.func("count",{returns="size_t",params={x.param("data","unsigned char const*"), x.param("len","size_t")}}),
  x.func("write_byte",{returns="char *",params={x.param("p","char *")}}),
  x.func("get_handle",{returns="const handle *"}),
  x.func("observe",{params={x.param("p","const handle *",{nullable=true})}}),
  x.func("echo",{returns="uint64_t",params={x.param("value","uint64_t")}}),
  x.func("deref",{returns="int",params={x.param("p","const int * const *")}}),
  x.func("self",{returns="int",params={x.param("self","int"), x.param("xbind_self","int")}}),
  x.func("xbind_self",{returns="int"}), x.func("type",{returns="int"}),
}''')
        self.execute(spec, "edge_sys", source, r'''
use domrustbind::ByteView;

fn main() {
    let view = ByteView::from_slice(b"a\0\xff");
    let mut byte: std::ffi::c_char = 0;
    unsafe {
        assert!(!edge_sys::flip(true));
        assert_eq!(edge_sys::count(view.data, view.size), 352);
        assert_eq!(edge_sys::count(std::ptr::null(), 0), 0);
        assert_eq!(*edge_sys::write_byte(&mut byte), b'a' as std::ffi::c_char);
        assert_eq!(byte, b'a' as std::ffi::c_char);
        let handle = edge_sys::get_handle();
        assert!(!handle.is_null());
        edge_sys::observe(handle);
        edge_sys::observe(std::ptr::null());
        assert_eq!(edge_sys::echo(u64::MAX), u64::MAX);
        assert_eq!(edge_sys::deref(&std::ptr::from_ref(&43)), 43);
        assert_eq!(edge_sys::xbind_xbind_self(-1, 9), 8);
        assert_eq!(edge_sys::xbind_self(), 7);
        assert_eq!(edge_sys::r#type(), 8);
    }
}
''', use_domrustbind=True)

    def test_header_verification_catches_signature_mismatch(self):
        self.write("wrong.h", 'extern "C" double wrong(void);\n')
        spec = self.spec('headers={"wrong.h"},targets={x.target("Rust")},'
                         'functions={x.func("wrong",{returns="int"})}')
        self.assertIn('crate_name = "fixture"', self.binding(spec))
        result = self.check_headers(spec)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("XBind signature mismatch: wrong", result.stderr)

    def test_unsupported_specs_have_no_output(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("f")}', "does not select Rust"),
            ('targets={x.target("Rust")},functions={}', "inventory-only"),
            ('targets={x.target("Rust")},functions={x.func("f",{symbol="other"})}', "binary symbol overrides"),
            ('targets={x.target("Rust",{abi="system"})},functions={x.func("f")}', "require the C ABI"),
            ('targets={x.target("Rust")},functions={x.func("f",{calling_convention="stdcall"})}',
             "require the C ABI"),
            ('targets={x.target("Rust",{crate="a-b"})},functions={x.func("f")}', "invalid Rust crate"),
            ('targets={x.target("Rust")},functions={x.func("f",{returns="missing_t"})}', "unmapped Rust"),
            ('targets={x.target("Rust")},functions={x.func("f",{returns="status_t"})},'
             'typedefs={x.typedef("status_t","i32")}', "unsupported Rust C ABI type"),
            ('targets={x.target("Rust")},functions={x.func("f",{returns="enum status"})},'
             'typedefs={x.typedef("enum status","u32")}', "unsupported Rust C ABI type"),
            ('targets={x.target("Rust")},functions={x.func("f",{returns="int"})},'
             'typedefs={x.typedef("int","f32")}', "unsupported Rust native type mapping"),
            ('targets={x.target("Rust")},functions={x.func("f",{returns="const char *"})},'
             'typedefs={x.typedef("const char *","*mut core::ffi::c_char")}', "unsupported Rust native type mapping"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                result = run(ARGS.cli, "--emit-rust", self.spec('headers={"test.h"},' + fields))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        result = run(ARGS.cli, "--emit-rust", self.spec('targets={x.target("Rust")},functions={x.func("f")}'))
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "")
        self.assertIn("require C headers for --emit-check", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "cli", "cc", "cxx", "work"):
        parser.add_argument("--" + name, required=True, type=Path)
    ARGS = parser.parse_args()
    ARGS.root, ARGS.cli, ARGS.work = (path.resolve() for path in (ARGS.root, ARGS.cli, ARGS.work))
    RUSTC = shutil.which("rustc")
    unittest.main(argv=[sys.argv[0]], verbosity=2)
