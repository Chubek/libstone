#!/usr/bin/env python3
"""Compile and run the generated OCaml modules with a local OCaml SDK."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


def run(args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=120, **kwargs)


class OCamlCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-ocaml-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def spec(self, body):
        spec = self.path / "spec.xbind"
        spec.write_text('local x = require("lxbind")\n' + body, encoding="utf-8")
        return spec

    def ocaml_sdk(self):
        ocamlc = shutil.which("ocamlc")
        if not ocamlc:
            self.skipTest("OCaml SDK is unavailable")
        headers = Path(self.good(run([ocamlc, "-where"])).strip())
        if not (headers / "caml/memory.h").is_file():
            self.skipTest("OCaml C development headers are unavailable")
        return ocamlc, headers

    def compile_c(self, source, output, *includes):
        return run([ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                    *[f"-I{path}" for path in includes], "-c", source, "-o", output],
                   cwd=self.path)

    def emit(self, spec, mode):
        return run([ARGS.cli, mode, spec])

    def write_bindings(self, spec, library):
        for mode, name in (("--emit-ocaml", f"{library}_stubs.c"),
                           ("--emit-ocaml-ml", f"{library}.ml")):
            generated = self.good(self.emit(spec, mode))
            self.assertEqual(generated, self.good(self.emit(spec, mode)))
            (self.path / name).write_text(generated, encoding="utf-8")

    def test_import_and_execute(self):
        ocamlc, headers = self.ocaml_sdk()
        hello = ARGS.root / "examples/hello"
        self.write_bindings(hello / "hello.xbind", "hello")
        self.write_bindings(ARGS.root / "Dogfooding.xbind", "dogfooding")
        (self.path / "edge.h").write_text('''#include <stddef.h>
#include <stdint.h>
typedef long long count_t;
count_t echo_count(count_t value);
int narrow(int value);
unsigned int unsigned_value(void);
uint64_t unsigned_max(void);
float echo_float(float value);
_Bool flip(_Bool value);
const char *choose(int a, int b, int c, int d, const char *first, const char *second);
const char *required(void);
const int *find_handle(_Bool found);
_Bool is_handle(const int *value);
void clear_handle(void *value);
_Bool boxed(void);
''', encoding="utf-8")
        (self.path / "edge.c").write_text('''#include "edge.h"
count_t echo_count(count_t value) { return value; }
int narrow(int value) { return value; }
unsigned int unsigned_value(void) { return UINT32_MAX; }
uint64_t unsigned_max(void) { return UINT64_MAX; }
float echo_float(float value) { return value; }
_Bool flip(_Bool value) { return !value; }
const char *choose(int a, int b, int c, int d, const char *first, const char *second) {
    return a + b + c + d == 42 ? (first ? first : second) : NULL;
}
const char *required(void) { return NULL; }
static int handle = 5;
const int *find_handle(_Bool found) { return found ? &handle : NULL; }
_Bool is_handle(const int *value) { return value == &handle && *value == 5; }
void clear_handle(void *value) { if (value) *(int *)value = 0; }
_Bool boxed(void) { return 1; }
''', encoding="utf-8")
        edge = self.spec('''return x.library {
  name = "unused", headers = {"edge.h"},
  targets = { x.target("OCaml", { library = "edge", typedefs = {
    x.typedef("count_t", "int64"), x.typedef("int", "int64"),
  } }) },
  typedefs = {
    x.typedef("count_t", "unsupported"), x.typedef("int", "unsupported"),
    x.typedef("uint64_t", "int64"),
    x.typedef("const int *", "opaque", { ownership = "borrowed" }),
  },
  functions = {
    x.func("echo_count", { returns = "count_t", params = { x.param("value", "count_t") } }),
    x.func("narrow", { returns = "int", params = { x.param("value", "int") } }),
    x.func("unsigned_value", { returns = "unsigned int" }),
    x.func("unsigned_max", { returns = "uint64_t" }),
    x.func("echo_float", { returns = "float", params = { x.param("value", "float") } }),
    x.func("flip", { returns = "bool", params = { x.param("value", "_Bool") } }),
    x.func("choose", { returns = "const char *", nullable = true, params = {
      x.param("a", "int"), x.param("b", "int"), x.param("c", "int"), x.param("d", "int"),
      x.param("first", "const char *", { nullable = true }),
      x.param("second", "const char *", { nullable = true }),
    } }),
    x.func("required", { returns = "const char *" }),
    x.func("find_handle", { returns = "const int *", nullable = true, params = {
      x.param("found", "bool"),
    } }),
    x.func("is_handle", { returns = "_Bool", params = { x.param("value", "const int *") } }),
    x.func("clear_handle", { returns = "void", params = {
      x.param("value", "void *", { nullable = true }),
    } }),
    x.func("boxed", { returns = "bool" }),
  },
}''')
        self.write_bindings(edge, "edge")

        modules = ["hello", "dogfooding", "edge"]
        stubs = [f"{module}_stubs.o" for module in modules]
        for module, include in zip(modules, (hello, ARGS.root, self.path)):
            self.good(self.compile_c(f"{module}_stubs.c", f"{module}_stubs.o", headers, include))
        implementations = [hello / "hello.c", ARGS.root / "xbind.c", self.path / "edge.c"]
        objects = []
        for source in implementations:
            obj = f"{source.stem}_impl.o"
            self.good(self.compile_c(source, obj, source.parent))
            objects.append(obj)

        (self.path / "main.ml").write_text(r'''let rejects_input fn =
  match fn () with
  | exception Invalid_argument _ -> ()
  | _ -> failwith "invalid input was accepted"

let rejects_result fn =
  match fn () with
  | exception Failure _ -> ()
  | _ -> failwith "invalid result was accepted"

let () =
  assert (Hello.hello_add 19 23 = 42);
  assert (Hello.hello_scale 2.5 4.0 = 10.0);
  assert (Hello.hello_greet None = "world");
  assert (Hello.hello_greet (Some "visitor") = "visitor");
  assert (Hello.hello_greet (Some "") = "");
  rejects_input (fun () -> Hello.hello_greet (Some "embedded\000NUL"));
  assert (Dogfooding.xbind_status_string 0 = "ok");
  assert (Dogfooding.xbind_target_count () > 0n);
  assert (Dogfooding.xbind_target_at 9999n = 0n);
  assert (Dogfooding.xbind_find_target "OCaml" <> 0n);
  rejects_input (fun () -> Dogfooding.xbind_target_at (-1n));
  assert (Edge.echo_count Int64.min_int = Int64.min_int);
  assert (Edge.echo_count Int64.max_int = Int64.max_int);
  assert (Edge.narrow (-7L) = -7L);
  rejects_input (fun () -> Edge.narrow Int64.max_int);
  assert (Edge.unsigned_value () = 4294967295L);
  rejects_result Edge.unsigned_max;
  assert (Edge.echo_float 2.5 = 2.5 && Float.is_nan (Edge.echo_float nan));
  rejects_input (fun () -> Edge.echo_float max_float);
  assert (not (Edge.flip true) && Edge.flip false);
  let choose = Edge.choose 10L 12L 5L 15L in
  assert (choose None None = None);
  assert (choose None (Some "visitor") = Some "visitor");
  assert (choose (Some "") (Some "ignored") = Some "");
  rejects_input (fun () -> choose (Some "one") (Some "two\000"));
  for i = 1 to 100 do
    let text = String.make (1024 * i) 't' in
    assert (choose None (Some text) = Some text);
    if i mod 10 = 0 then Gc.compact ()
  done;
  rejects_result Edge.required;
  assert (Edge.find_handle false = None);
  let handle = Option.get (Edge.find_handle true) in
  assert (handle <> 0n && Edge.is_handle handle);
  rejects_input (fun () -> Edge.is_handle 0n);
  rejects_input (fun () -> Edge.clear_handle (Some 0n));
  Edge.clear_handle None;
  Edge.clear_handle (Some handle);
  assert (not (Edge.is_handle handle));
  assert (Edge.boxed ())
''', encoding="utf-8")
        modes = [(ocamlc, ["-custom"], "bytecode")]
        if ocamlopt := shutil.which("ocamlopt"):
            modes.append((ocamlopt, [], "native"))
        for compiler, flags, mode in modes:
            with self.subTest(mode=mode):
                executable = self.path / f"demo-{mode}"
                self.good(run([compiler, *flags, "-o", executable, *stubs, *objects,
                               *[f"{module}.ml" for module in modules], "main.ml"], cwd=self.path))
                self.good(run([executable], cwd=self.path))

    def test_signature_mismatch_is_a_c_compile_error(self):
        _, headers = self.ocaml_sdk()
        self.write_bindings(self.spec('''return x.library {
  name = "wrong", headers = {"wrong.h"}, targets = {x.target("OCaml")},
  functions = {x.func("wrong", { returns = "int", params = {x.param("name", "const char *")} })},
}'''), "wrong")
        cases = [
            ("double wrong(const char *);", "XBind signature mismatch"),
            ("int wrong(char *);", "XBind signature mismatch"),
            ("int wrong(const char *, ...);", "XBind signature mismatch"),
            ("int wrong();", "strict-prototypes"),
        ]
        for declaration, diagnostic in cases:
            with self.subTest(declaration=declaration):
                (self.path / "wrong.h").write_text(declaration + "\n", encoding="utf-8")
                result = self.compile_c("wrong_stubs.c", "wrong_stubs.o", headers)
                self.assertNotEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn(diagnostic, result.stderr)

    def test_unsupported_manifests_emit_nothing(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("ok")}', "does not select OCaml"),
            ('targets={x.target("OCaml",{abi="system"})},functions={x.func("ok")}', "require the C ABI"),
            ('functions={x.func("ok",{calling_convention="system"})}', "require the C ABI"),
            ('targets={x.target("OCaml",{library="bad-name"})},functions={x.func("ok")}',
             "invalid OCaml library name"),
            ('targets={x.target("OCaml")}', "inventory-only"),
            ('functions={x.func("alias",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("unknown",{returns="unknown_t"})}', "unmapped OCaml type"),
            ('functions={x.func("buf",{returns="char *",ownership="out_string"})}', "out-buffer"),
            ('functions={x.func("buf",{returns="void *",ownership="owned"})}', "unmanaged single pointer"),
            ('functions={x.func("bytes",{returns="const unsigned char *"})}', "pointer-length contract"),
            ('functions={x.func("str",{params={x.param("ptr","char *")}})}', "borrowed const char *"),
            ('functions={x.func("str",{returns="const char *",encoding="utf-16"})}',
             "unsupported OCaml string encoding"),
            ('functions={x.func("let"),x.func("xbind_let")}', "duplicate exported OCaml name"),
            ('typedefs={x.typedef("int","vector")},functions={x.func("number",{returns="int"})}',
             "unsupported OCaml native type"),
        ]
        for mode in ("--emit-ocaml", "--emit-ocaml-ml"):
            for fields, diagnostic in cases:
                with self.subTest(mode=mode, fields=fields):
                    target = "" if fields.startswith("targets=") else 'targets={x.target("OCaml")},'
                    result = self.emit(self.spec('return x.library{name="test",headers={"fixture.h"},'
                                                 + target + fields + '}'), mode)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, "")
                    self.assertIn(diagnostic, result.stderr)
            result = self.emit(self.spec('return x.library{name="test",targets={x.target("OCaml")},'
                                         'functions={x.func("ok")}}'), mode)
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
