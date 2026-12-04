#!/usr/bin/env python3
"""Compile and load generated Tcl packages using the local Tcl 8.6 SDK."""
from __future__ import annotations

import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=120, **kwargs)


class TclCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-tcl-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def spec(self, body):
        spec = self.path / "spec.xbind"
        spec.write_text('local x = require("lxbind")\n' + body, encoding="utf-8")
        return spec

    def emit(self, spec):
        return run([ARGS.cli, "--emit-tcl", spec])

    def sdk(self):
        tclsh = shutil.which("tclsh8.6") or shutil.which("tclsh")
        pkg_config = shutil.which("pkg-config")
        if not tclsh or not pkg_config:
            self.skipTest("Tcl shell or pkg-config is unavailable")
        patchlevel = self.good(run([tclsh], input="puts [info patchlevel]\n")).strip()
        if patchlevel.split(".")[:2] != ["8", "6"]:
            self.skipTest("Tcl 8.6 shell is unavailable")
        for package in ("tcl8.6", "tcl"):
            version = run([pkg_config, "--modversion", package])
            if version.returncode == 0 and version.stdout.strip().split(".")[:2] == ["8", "6"]:
                break
        else:
            self.skipTest("Tcl 8.6 development package is unavailable")
        cflags = shlex.split(self.good(run([pkg_config, "--cflags", package])))
        libs = shlex.split(self.good(run([pkg_config, "--libs", package])))
        suffix = self.good(run([tclsh], input="puts [info sharedlibextension]\n")).strip()
        return tclsh, cflags, libs, suffix

    def build(self, spec, library, native, cflags, libs, suffix):
        generated = self.good(self.emit(spec))
        self.assertEqual(generated, self.good(self.emit(spec)))
        glue = self.path / f"{library}_glue.cpp"
        glue.write_text(generated, encoding="utf-8")
        obj = self.path / f"{library}_impl.o"
        self.good(run([ARGS.cc, "-std=c11", "-fPIC", "-Wall", "-Wextra", "-Werror",
                       "-c", native, "-o", obj], cwd=self.path))
        output = self.path / f"{library}{suffix}"
        link = "-dynamiclib" if sys.platform == "darwin" else "-shared"
        self.good(run([ARGS.cxx, "-std=c++20", "-fPIC", link, "-Wall", "-Wextra", "-Werror",
                       f"-I{native.parent}", *cflags, glue, obj, "-o", output, *libs], cwd=self.path))
        return output

    def test_load_and_execute(self):
        tclsh, cflags, libs, suffix = self.sdk()
        hello = ARGS.root / "examples/hello"
        hello_pkg = self.build(hello / "hello.xbind", "hello", hello / "hello.c", cflags, libs, suffix)
        dogfood_pkg = self.build(ARGS.root / "Dogfooding.xbind", "dogfooding", ARGS.root / "xbind.c",
                                 cflags, libs, suffix)
        (self.path / "edge.h").write_text('''#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint64_t count_t;
count_t echo_count(count_t value);
int64_t echo_signed(int64_t value);
short narrow(short value);
float echo_float(float value);
bool flip(bool value);
const char *choose(const char *first, const char *second);
const char *required(void);
const char *invalid(void);
bool external_utf8(const char *value);
const int *find_handle(bool found);
bool is_handle(const int *value);
bool nullable_handle(const int *value);
bool is_other_handle(const long *value);
void no_result(void);
#ifdef __cplusplus
}
#endif
''', encoding="utf-8")
        native = self.path / "edge.c"
        native.write_text('''#include "edge.h"
#include <string.h>
count_t echo_count(count_t value) { return value; }
int64_t echo_signed(int64_t value) { return value; }
short narrow(short value) { return value; }
float echo_float(float value) { return value; }
bool flip(bool value) { return !value; }
const char *choose(const char *first, const char *second) { return first ? first : second; }
const char *required(void) { return 0; }
const char *invalid(void) { return "\\xff"; }
bool external_utf8(const char *value) { return strcmp(value, "\\xf0\\x9f\\x98\\x80") == 0; }
static const int handle = 5;
const int *find_handle(bool found) { return found ? &handle : 0; }
bool is_handle(const int *value) { return value == &handle && *value == 5; }
bool nullable_handle(const int *value) { return !value || is_handle(value); }
bool is_other_handle(const long *value) { return value != 0; }
void no_result(void) {}
''', encoding="utf-8")
        spec = self.spec('''return x.library {
  name = "unused", version = "1.2b3", headers = {"edge.h"},
  targets = { x.target("Tcl", { package = "MiXeD", typedefs = {
    x.typedef("count_t", "integer"),
  } }) },
  typedefs = {
    x.typedef("count_t", "unsupported"), x.typedef("int64_t", "integer"),
    x.typedef("short", "int"),
    x.typedef("const int *", "opaque", { ownership = "borrowed" }),
    x.typedef("const long *", "opaque", { ownership = "borrowed" }),
  },
  functions = {
    x.func("echo_count", { returns = "count_t", params = { x.param("value", "count_t") } }),
    x.func("echo_signed", { returns = "int64_t", params = { x.param("value", "int64_t") } }),
    x.func("narrow", { returns = "short", params = { x.param("value", "short") } }),
    x.func("echo_float", { returns = "float", params = { x.param("value", "float") } }),
    x.func("flip", { returns = "bool", params = { x.param("value", "bool") } }),
    x.func("choose", { returns = "const char *", nullable = true, params = {
      x.param("first", "const char *", { nullable = true }),
      x.param("second", "const char *", { nullable = true }),
    } }),
    x.func("required", { returns = "const char *" }),
    x.func("invalid", { returns = "const char *" }),
    x.func("external_utf8", { returns = "bool", params = { x.param("value", "const char *") } }),
    x.func("find_handle", { returns = "const int *", nullable = true, params = {
      x.param("found", "bool"),
    } }),
    x.func("is_handle", { returns = "bool", params = { x.param("value", "const int *") } }),
    x.func("nullable_handle", { returns = "bool", params = {
      x.param("value", "const int *", { nullable = true }),
    } }),
    x.func("is_other_handle", { returns = "bool", params = { x.param("value", "const long *") } }),
    x.func("no_result"),
  },
}''')
        edge_pkg = self.build(spec, "edge", native, cflags, libs, suffix)
        script = self.path / "main.tcl"
        script.write_text(r'''
proc require_true {expression} {
    if {![uplevel 1 [list expr $expression]]} {error "failed: $expression"}
}
proc rejects {script diagnostic} {
    if {![catch {uplevel 1 $script} message] || [string first $diagnostic $message] < 0} {
        error "expected $diagnostic from $script, got '$message'"
    }
}
lassign $argv hello dogfood edge
load $hello Hello
load $dogfood Dogfooding
load $edge MiXeD
require_true {[package require hello] eq "0.1.0"}
require_true {[package require -exact MiXeD 1.2b3] eq "1.2b3"}
require_true {[::hello::hello_add 19 23] == 42}
require_true {[::hello::hello_scale 2.5 4] == 10}
require_true {[::hello::hello_greet {}] eq "world"}
require_true {[::hello::hello_greet [list "some visitor"]] eq "some visitor"}
require_true {[::hello::hello_greet [list ""]] eq ""}
rejects {::hello::hello_add 19} {wrong # args}
rejects {::hello::hello_greet {two elements}} {zero- or one-element list}
rejects {::hello::hello_greet [list "embedded\u0000NUL"]} {embedded NUL}

require_true {[::dogfooding::xbind_status_string 0] eq "ok"}
require_true {[::dogfooding::xbind_target_count] > 0}
require_true {[::dogfooding::xbind_target_at 9999] eq ""}
require_true {[::dogfooding::xbind_find_target Tcl] ne ""}
rejects {::dogfooding::xbind_target_at -1} {integer argument out of range}

require_true {[::MiXeD::echo_count 18446744073709551615] == 18446744073709551615}
require_true {[::MiXeD::echo_count 0xffffffffffffffff] == 18446744073709551615}
require_true {[::MiXeD::echo_signed -9223372036854775808] == -9223372036854775808}
require_true {[::MiXeD::echo_signed 9223372036854775807] == 9223372036854775807}
rejects {::MiXeD::echo_count 18446744073709551616} {integer argument out of range}
rejects {::MiXeD::echo_signed 18446744073709551615} {integer argument out of range}
rejects {::MiXeD::echo_signed -9223372036854775809} {integer argument out of range}
require_true {[::MiXeD::narrow -7] == -7}
rejects {::MiXeD::narrow 65536} {integer argument out of range}
rejects {::MiXeD::narrow 2.5} integer
require_true {[::MiXeD::echo_float 2.5] == 2.5}
rejects {::MiXeD::echo_float 1e100} {floating-point argument out of range}
require_true {![::MiXeD::flip true] && [::MiXeD::flip no]}
rejects {::MiXeD::flip maybe} boolean
require_true {[llength [::MiXeD::choose {} {}]] == 0}
require_true {[lindex [::MiXeD::choose {} [list "some visitor"]] 0] eq "some visitor"}
require_true {[llength [::MiXeD::choose [list ""] [list other]]] == 1}
require_true {[lindex [::MiXeD::choose [list ""] [list other]] 0] eq ""}
rejects {::MiXeD::choose [list first] [list "a\u0000b"]} {embedded NUL}
rejects {::MiXeD::required} {returned NULL}
rejects {::MiXeD::invalid} {not UTF-8}
set emoji [encoding convertfrom utf-8 [binary format H* f09f9880]]
require_true {[::MiXeD::external_utf8 $emoji]}
require_true {[::hello::hello_greet [list $emoji]] eq $emoji}
require_true {[::MiXeD::no_result] eq ""}
require_true {[llength [::MiXeD::find_handle false]] == 0}
set handle [lindex [::MiXeD::find_handle true] 0]
require_true {[::MiXeD::is_handle $handle]}
require_true {[::MiXeD::nullable_handle {}] && [::MiXeD::nullable_handle [list $handle]]}
rejects {::MiXeD::is_other_handle $handle} {opaque handle}
set forged [string range "[set handle]!" 0 end-1]
rejects {::MiXeD::is_handle $forged} {opaque handle}
require_true {[::MiXeD::is_handle $handle]}
''', encoding="utf-8")
        self.good(run([tclsh, script, hello_pkg, dogfood_pkg, edge_pkg], cwd=self.path))

    def test_signature_mismatch_is_a_compile_error(self):
        _, cflags, _, _ = self.sdk()
        spec = self.spec('''return x.library {
  name = "wrong", headers = {"wrong.h"}, targets = {x.target("Tcl")},
  functions = {x.func("wrong", { returns = "int", params = {x.param("name", "const char *")} })},
}''')
        (self.path / "wrong.cpp").write_text(self.good(self.emit(spec)), encoding="utf-8")
        for declaration in ("double wrong(const char *);", "int wrong(char *);",
                            "int wrong(const char *, ...);"):
            with self.subTest(declaration=declaration):
                (self.path / "wrong.h").write_text(declaration + "\n", encoding="utf-8")
                result = run([ARGS.cxx, "-std=c++20", "-fsyntax-only", *cflags, "wrong.cpp"],
                             cwd=self.path)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("XBind signature mismatch", result.stderr)

    def test_unsupported_manifests_emit_nothing(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("ok")}', "does not select Tcl"),
            ('targets={x.target("Tcl",{abi="system"})},functions={x.func("ok")}', "require the C ABI"),
            ('targets={x.target("Tcl",{package="bad-name"})},functions={x.func("ok")}',
             "invalid Tcl package name"),
            ('version="1.0-rc1",functions={x.func("ok")}', "invalid Tcl package version"),
            ('targets={x.target("Tcl")}', "inventory-only"),
            ('functions={x.func("alias",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("unknown",{returns="unknown_t"})}', "unmapped Tcl type"),
            ('functions={x.func("buf",{returns="char *",ownership="out_string"})}', "out-buffer"),
            ('functions={x.func("buf",{returns="void *",ownership="owned"})}', "unmanaged single pointer"),
            ('functions={x.func("bytes",{returns="const unsigned char *"})}', "pointer-length contract"),
            ('functions={x.func("str",{params={x.param("ptr","char *")}})}', "borrowed const char *"),
            ('functions={x.func("str",{returns="const char *",encoding="utf-16"})}',
             "unsupported Tcl string encoding"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                target = "" if fields.startswith("targets=") else 'targets={x.target("Tcl")},'
                result = self.emit(self.spec('return x.library{name="test",headers={"fixture.h"},'
                                             + target + fields + '}'))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        result = self.emit(self.spec('return x.library{name="test",targets={x.target("Tcl")},'
                                     'functions={x.func("ok")}}'))
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(result.stdout, "")
        self.assertIn("require C headers", result.stderr)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", required=True, type=lambda s: Path(s).resolve())
    parser.add_argument("--cli", required=True, type=lambda s: Path(s).resolve())
    parser.add_argument("--cc", required=True)
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--work", required=True, type=lambda s: Path(s).resolve())
    ARGS, remaining = parser.parse_known_args()
    unittest.main(argv=[__file__, *remaining])
