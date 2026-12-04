#!/usr/bin/env python3
"""Compile and execute an XBind bridge with the local SML/NJ NLFFI SDK."""
from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=120, **kwargs)


class SMLNJCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-smlnj-", dir=ARGS.work)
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
        return self.write("spec.xbind", 'local x = require("lxbind")\n'
                          'return x.library{name="test", headers={"fixture.h"},' + fields + '}\n')

    def emit(self, flag, spec):
        return run([ARGS.cli, flag, spec])

    def check_c_sdk(self):
        if sys.platform != "linux":
            self.skipTest("SML/NJ NLFFI bridge requires x86 Linux")
        probe = run([ARGS.cc, "-m32", "-std=c11", "-shared", "-fPIC", "-x", "c", "-",
                     "-o", self.path / "probe.so"], input="#include <limits.h>\nint probe(void) { return CHAR_BIT; }\n")
        if probe.returncode:
            self.skipTest("32-bit x86 C SDK unavailable: " + probe.stderr.strip())
        self.assertEqual((self.path / "probe.so").read_bytes()[:5], b"\x7fELF\x01")

    def compile_bridge(self, name, *sources):
        return run([ARGS.cc, "-m32", "-std=c11", "-shared", "-fPIC", "-Wl,-z,defs",
                    "-DXBIND_SMLNJ_IMPLEMENTATION", "-I", self.path,
                    "-o", f"lib{name}.so", *sources], cwd=self.path)

    def make_binding(self, spec, name, structure, *sources):
        bridge = self.good(self.emit("--emit-smlnj-c", spec))
        sml = self.good(self.emit("--emit-smlnj", spec))
        self.assertEqual(bridge, self.good(self.emit("--emit-smlnj-c", spec)))
        self.assertEqual(sml, self.good(self.emit("--emit-smlnj", spec)))
        self.write(f"{name}.sml", sml)
        c_path = self.write(f"{name}.c", bridge)
        self.good(self.compile_bridge(name, c_path, *sources))
        library = f"{structure}XBindLibrary"
        self.write(f"{name}_library.sml", f'''\
structure {library} = struct
  val lib = DynLinkage.open_lib {{name = "./lib{name}.so", global = false, lazy = false}}
  fun libh name =
    let val symbol = DynLinkage.lib_symbol (lib, name)
    in fn () => DynLinkage.addr symbol end
end
''')
        self.good(run([self.nlffigen, "-t", "x86-unix", "-dir", f"{name}_raw",
                       "-include", f"../{name}_library.sml", "-include", "$c/c.cm",
                       "-libhandle", f"{library}.libh", c_path.name], cwd=self.path))

    def test_import_and_execute_hello_and_edge_cases(self):
        sml = shutil.which("sml") or shutil.which("smlnj")
        self.nlffigen = shutil.which("ml-nlffigen")
        if not sml or not self.nlffigen:
            self.skipTest("SML/NJ SDK with ml-nlffigen is unavailable")
        probe = self.good(run([sml], input='val _ = print ("XBIND_ARCH:" ^ SMLofNJ.SysInfo.getHostArch () ^ "\\n");\n'
                              'val _ = if CM.make "$c/c.cm" then print "XBIND_NLFFI\\n" else ();\n',
                              cwd=self.path))
        if "XBIND_ARCH:" not in probe:
            self.fail(probe)
        if "XBIND_ARCH:X86\n" not in probe:
            self.skipTest("SML/NJ runtime does not support the x86 NLFFI ABI")
        if "XBIND_NLFFI\n" not in probe:
            self.skipTest("SML/NJ NLFFI CM library unavailable: " + probe.strip())
        self.check_c_sdk()

        hello = ARGS.root / "examples/hello"
        shutil.copyfile(hello / "hello.h", self.path / "hello.h")
        self.make_binding(hello / "hello.xbind", "hello_bridge", "Hello", hello / "hello.c")
        self.write("fixture.h", """\
#include <stdbool.h>
int echo_int(int value);
unsigned int echo_word(unsigned int value);
int get_max(void);
bool flip(bool value);
const char *choose(const char *first, const char *second);
const char *required(void);
void observe(void);
""")
        native = self.write("native.c", """\
#include "fixture.h"
int echo_int(int value) { return value; }
unsigned int echo_word(unsigned int value) { return value; }
int get_max(void) { return 2147483647; }
bool flip(bool value) { return !value; }
const char *choose(const char *first, const char *second) { return first ? first : second; }
const char *required(void) { return 0; }
void observe(void) {}
""")
        edge = self.spec('''targets={x.target("SMLNJ",{structure="Edge", typedefs={
  x.typedef("int","Int32.int"),
}})}, functions={
  x.func("echo_int",{returns="int",params={x.param("value","int")}}),
  x.func("echo_word",{returns="unsigned int",params={x.param("value","unsigned int")}}),
  x.func("get_max",{returns="int"}),
  x.func("flip",{returns="bool",params={x.param("value","bool")}}),
  x.func("choose",{returns="const char *",nullable=true,params={
    x.param("first","const char *",{nullable=true}),
    x.param("second","const char *",{nullable=true}),
  }}),
  x.func("required",{returns="const char *"}),
  x.func("observe"),
}''')
        self.make_binding(edge, "edge_bridge", "Edge", native)
        self.write("sources.cm", '''\
Group is
  $/basis.cm
  $c/c.cm
  hello_bridge_raw/nlffi-generated.cm
  edge_bridge_raw/nlffi-generated.cm
  hello_bridge.sml
  edge_bridge.sml
''')
        self.write("main.sml", r'''
fun check true = ()
  | check false = raise Fail "unexpected binding result";
fun rejects call = ((call (); false) handle Fail _ => true);
val () = check (Hello.hello_add (19, 23) = 42);
val () = check ((Hello.hello_add (1073741823, 1); false) handle Overflow => true);
val () = check (Real.== (Hello.hello_scale (2.5, 4.0), 10.0));
val () = check (Hello.hello_greet NONE = "world");
val () = check (Hello.hello_greet (SOME "") = "");
val () = check (Hello.hello_greet (SOME "visitor") = "visitor");
val () = check (rejects (fn () => Hello.hello_greet (SOME "a\000b")));
val () = check (Edge.echo_int ~2147483648 = ~2147483648);
val () = check (Edge.get_max () = 2147483647);
val () = check (Edge.echo_word 0wxFFFFFFFF = 0wxFFFFFFFF);
val () = check (Edge.flip false andalso not (Edge.flip true));
val () = check (Edge.choose (NONE, NONE) = NONE);
val () = check (Edge.choose (NONE, SOME "second") = SOME "second");
val () = check (Edge.choose (SOME "first", SOME "second") = SOME "first");
val () = check (rejects (fn () => Edge.choose (SOME "first", SOME "\000")));
val () = check (rejects Edge.required);
val () = Edge.observe ();
val () = print "XBIND_SMLNJ_OK\n";
''')
        output = self.good(run([sml], input='CM.make "sources.cm";\nuse "main.sml";\n', cwd=self.path))
        self.assertIn("XBIND_SMLNJ_OK\n", output)

    def test_c_signature_mismatch(self):
        self.check_c_sdk()
        spec = self.spec('targets={x.target("SMLNJ")},functions={'
                         'x.func("wrong",{returns="int",params={x.param("name","const char *")}})}')
        bridge = self.write("bridge.c", self.good(self.emit("--emit-smlnj-c", spec)))
        for declaration, diagnostic in [
            ("double wrong(const char *);", "XBind signature mismatch"),
            ("int wrong(char *);", "XBind signature mismatch"),
            ("int wrong(const char *, ...);", "XBind signature mismatch"),
            ("int __attribute__((stdcall)) wrong(const char *);", "XBind signature mismatch"),
            ("int wrong();", "strict-prototypes"),
        ]:
            with self.subTest(declaration=declaration):
                self.write("fixture.h", declaration + "\n")
                result = self.compile_bridge("wrong", bridge)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(diagnostic, result.stderr)

    def test_unsupported_manifests_emit_nothing(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("ok")}', "does not select SMLNJ"),
            ('targets={x.target("SMLNJ",{abi="system"})},functions={x.func("ok")}', "require the C ABI"),
            ('targets={x.target("SMLNJ",{structure="invalid.name"})},functions={x.func("ok")}',
             "invalid SML/NJ structure"),
            ('targets={x.target("SMLNJ")}', "inventory-only"),
            ('functions={x.func("alias",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("ok",{calling_convention="stdcall"})}', "require the C ABI"),
            ('functions={x.func("unknown",{returns="unknown_t"})}', "unmapped SML/NJ type"),
            ('functions={x.func("ok",{returns="const char *",ownership="out_string"})}', "out-buffer"),
            ('functions={x.func("ok",{returns="const char *",ownership="owned"})}', "require borrowed"),
            ('functions={x.func("ok",{returns="const char *",encoding="utf-16"})}', "string encoding"),
            ('functions={x.func("if")}', "invalid SML/NJ function"),
            ('typedefs={x.typedef("int","array")},functions={x.func("ok",{returns="int"})}',
             "unsupported SML/NJ native type"),
            ('typedefs={x.typedef("double","int")},functions={x.func("ok",{returns="double"})}',
             "incompatible SML/NJ mapping"),
        ]
        for fields, diagnostic in cases:
            target = "" if fields.startswith("targets=") else 'targets={x.target("SMLNJ")},'
            spec = self.spec(target + fields)
            for flag in ("--emit-smlnj", "--emit-smlnj-c"):
                with self.subTest(fields=fields, flag=flag):
                    result = self.emit(flag, spec)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, "")
                    self.assertIn(diagnostic, result.stderr)

        no_headers = self.write("no_headers.xbind", '''\
local x = require("lxbind")
return x.library{name="test",targets={x.target("SMLNJ")},functions={x.func("ok")}}
''')
        for flag in ("--emit-smlnj", "--emit-smlnj-c"):
            result = self.emit(flag, no_headers)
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
