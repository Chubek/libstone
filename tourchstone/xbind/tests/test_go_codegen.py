#!/usr/bin/env python3
"""Compile and run the generated Go packages using a local cgo toolchain."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile
import unittest


def run(args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=120, **kwargs)


class GoCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-go-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def emit(self, spec):
        return run([ARGS.cli, "--emit-go", spec])

    def spec(self, body):
        spec = self.path / "spec.xbind"
        spec.write_text('local x = require("lxbind")\n' + body, encoding="utf-8")
        return spec

    def go_env(self):
        go = shutil.which("go")
        if not go:
            self.skipTest("Go SDK is unavailable")
        env = dict(os.environ, GOENV="off", GOFLAGS="", GOWORK="off", GO111MODULE="on",
                   GOTOOLCHAIN="local", GOPROXY="off", GOSUMDB="off", CGO_ENABLED="1",
                   CC=shlex.quote(str(ARGS.cc)))
        for key in ("CGO_CFLAGS", "CGO_CPPFLAGS", "CGO_CXXFLAGS", "CGO_LDFLAGS"):
            env.pop(key, None)
        version, host_os, host_arch = self.good(
            run([go, "env", "GOVERSION", "GOHOSTOS", "GOHOSTARCH"], env=env)).splitlines()
        if match := re.match(r"go(\d+)\.(\d+)", version):
            if tuple(map(int, match.groups())) < (1, 20):
                self.skipTest("Go 1.20 or newer is required")
        targets = json.loads(self.good(run([go, "tool", "dist", "list", "-json"], env=env)))
        if not any(t["GOOS"] == host_os and t["GOARCH"] == host_arch and t["CgoSupported"] for t in targets):
            self.skipTest(f"cgo is unavailable on {host_os}/{host_arch}")
        return go, dict(env, GOOS=host_os, GOARCH=host_arch)

    def write_package(self, spec, package, native=None):
        directory = self.path / package
        directory.mkdir()
        generated = self.good(self.emit(spec))
        self.assertEqual(generated, self.good(self.emit(spec)))
        (directory / "bindings.go").write_text(generated, encoding="utf-8")
        if native is not None:
            shutil.copyfile(native, directory / "native.c")

    def test_import_and_execute_hello_dogfooding_and_edge_cases(self):
        go, env = self.go_env()
        hello = ARGS.root / "examples/hello"
        self.write_package(hello / "hello.xbind", "hello", hello / "hello.c")
        self.write_package(ARGS.root / "Dogfooding.xbind", "dogfooding", ARGS.root / "xbind.c")
        (self.path / "edge.h").write_text('''#include <stddef.h>
typedef size_t count_t;
count_t echo_count(count_t value);
int narrow(int value);
unsigned int unsigned_value(void);
float echo_float(float value);
_Bool flip(_Bool value);
const char *choose(const char *first, const char *second);
const char *required(void);
const int *get_handle(void);
_Bool is_handle(const int *value);
void clear_handle(void *value);
''', encoding="utf-8")
        native = self.path / "edge.c"
        native.write_text('''#include "edge.h"
count_t echo_count(count_t value) { return value; }
int narrow(int value) { return value; }
unsigned int unsigned_value(void) { return (unsigned int)-1; }
float echo_float(float value) { return value; }
_Bool flip(_Bool value) { return !value; }
const char *choose(const char *first, const char *second) { return first ? first : second; }
const char *required(void) { return NULL; }
static int handle = 5;
const int *get_handle(void) { return &handle; }
_Bool is_handle(const int *value) { return value == &handle && *value == 5; }
void clear_handle(void *value) { if (value) *(int *)value = 0; }
''', encoding="utf-8")
        edge = self.spec('''return x.library {
  name = "unused", headers = {"edge.h"},
  targets = { x.target("Go", { package = "edge", typedefs = {
    x.typedef("count_t", "uint"), x.typedef("int", "int64"),
  } }) },
  typedefs = {
    x.typedef("count_t", "unsupported"), x.typedef("int", "unsupported"),
    x.typedef("float", "float64"),
    x.typedef("unsigned int", "int32"),
    x.typedef("const int *", "opaque", { ownership = "borrowed" }),
  },
  functions = {
    x.func("echo_count", { returns = "count_t", params = { x.param("value", "count_t") } }),
    x.func("narrow", { returns = "int", params = { x.param("value", "int") } }),
    x.func("unsigned_value", { returns = "unsigned int" }),
    x.func("echo_float", { returns = "float", params = { x.param("value", "float") } }),
    x.func("flip", { returns = "bool", params = { x.param("value", "_Bool") } }),
    x.func("choose", { returns = "const char *", nullable = true, params = {
      x.param("first", "const char *", { nullable = true }),
      x.param("second", "const char *", { nullable = true }),
    } }),
    x.func("required", { returns = "const char *" }),
    x.func("get_handle", { returns = "const int *", nullable = false }),
    x.func("is_handle", { returns = "_Bool", params = { x.param("value", "const int *") } }),
    x.func("clear_handle", { returns = "void", params = {
      x.param("value", "void *", { nullable = true }),
    } }),
  },
}''')
        self.write_package(edge, "edge", native)
        native.unlink()
        include_dirs = [hello, ARGS.root, self.path]
        env["CGO_CFLAGS"] = " ".join(shlex.quote(f"-I{p}") for p in include_dirs)
        (self.path / "go.mod").write_text("module xbind.example\n\ngo 1.20\n", encoding="utf-8")
        (self.path / "main.go").write_text(r'''package main

import (
    "math"
    "xbind.example/dogfooding"
    "xbind.example/edge"
    "xbind.example/hello"
)

func check(ok bool) {
    if !ok {
        panic("unexpected binding result")
    }
}

func rejects(call func()) {
    defer func() {
        if recover() == nil {
            panic("invalid value accepted")
        }
    }()
    call()
}

func main() {
    world, empty, bad := "visitor", "", "embedded\x00NUL"
    check(hello.HelloAdd(19, 23) == 42)
    check(hello.HelloScale(2.5, 4) == 10)
    check(hello.HelloGreet(nil) == "world" && hello.HelloGreet(&world) == world)
    check(hello.HelloGreet(&empty) == "")
    rejects(func() { hello.HelloGreet(&bad) })
    check(dogfooding.XbindStatusString(0) == "ok")
    check(dogfooding.XbindTargetCount() > 0 && dogfooding.XbindTargetAt(^uint(0)) == nil)
    check(dogfooding.XbindFindTarget("Go") != nil)
    check(edge.EchoCount(^uint(0)) == ^uint(0) && edge.Narrow(-7) == -7)
    rejects(func() { edge.Narrow(1 << 60) })
    rejects(func() { edge.UnsignedValue() })
    check(edge.EchoFloat(2.5) == 2.5 && math.IsNaN(edge.EchoFloat(math.NaN())))
    rejects(func() { edge.EchoFloat(math.MaxFloat64) })
    check(!edge.Flip(true) && edge.Flip(false))
    check(edge.Choose(nil, nil) == nil)
    check(*edge.Choose(nil, &world) == world && *edge.Choose(&empty, &world) == "")
    rejects(func() { edge.Choose(&world, &bad) })
    rejects(func() { edge.Required() })
    handle := edge.GetHandle()
    check(handle != nil && edge.IsHandle(handle))
    rejects(func() { edge.IsHandle(nil) })
    edge.ClearHandle(nil)
    edge.ClearHandle(handle)
    check(!edge.IsHandle(handle))
}
''', encoding="utf-8")
        self.good(run([go, "run", "."], cwd=self.path, env=env))

    def test_signature_mismatch_is_a_cgo_compile_error(self):
        go, env = self.go_env()
        env["CGO_CFLAGS"] = "-std=gnu11"
        spec = self.spec('''return x.library {
  name = "wrong", headers = {"wrong.h"}, targets = {x.target("Go")},
  functions = {x.func("wrong", { returns = "int", params = {x.param("name", "const char *")} })},
}''')
        (self.path / "go.mod").write_text("module xbind.example\n\ngo 1.20\n", encoding="utf-8")
        generated = self.good(self.emit(spec))
        (self.path / "bindings.go").write_text(generated, encoding="utf-8")
        cases = [
            ("double wrong(const char *);", "XBind signature mismatch"),
            ("int wrong(char *);", "XBind signature mismatch"),
            ("int wrong(const char *, ...);", "XBind signature mismatch"),
            ("int wrong();", "strict-prototypes"),
        ]
        for declaration, diagnostic in cases:
            with self.subTest(declaration=declaration):
                (self.path / "wrong.h").write_text(declaration + "\n", encoding="utf-8")
                result = run([go, "build", "."], cwd=self.path, env=env)
                self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn(diagnostic, result.stderr)

    def test_unsupported_manifests_emit_nothing(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("ok")}', "does not select Go"),
            ('targets={x.target("Go",{abi="system"})},functions={x.func("ok")}', "require the C ABI"),
            ('targets={x.target("Go",{package="go"})},functions={x.func("ok")}', "invalid Go library package"),
            ('targets={x.target("Go")}', "inventory-only"),
            ('functions={x.func("alias",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("unknown",{returns="unknown_t"})}', "unmapped Go type"),
            ('functions={x.func("buf",{returns="char *",ownership="out_string"})}', "out-buffer"),
            ('functions={x.func("buf",{returns="void *",ownership="owned"})}', "unmanaged single pointer"),
            ('functions={x.func("bytes",{returns="const unsigned char *"})}', "pointer-length contract"),
            ('functions={x.func("str",{params={x.param("ptr","char *")}})}', "borrowed const char *"),
            ('functions={x.func("str",{returns="const char *",encoding="utf-16"})}', "unsupported Go string encoding"),
            ('functions={x.func("same_name"),x.func("same__name")}', "duplicate exported Go name"),
            ('typedefs={x.typedef("int","vector")},functions={x.func("number",{returns="int"})}',
             "unsupported Go native type"),
        ]
        for fields, diagnostic in cases:
            with self.subTest(fields=fields):
                target = "" if fields.startswith("targets=") else 'targets={x.target("Go")},'
                result = self.emit(self.spec('return x.library{name="test",headers={"fixture.h"},'
                                             + target + fields + '}'))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(result.stdout, "")
                self.assertIn(diagnostic, result.stderr)
        result = self.emit(self.spec('return x.library{name="test",targets={x.target("Go")},'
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
