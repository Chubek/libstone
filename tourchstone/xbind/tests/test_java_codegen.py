#!/usr/bin/env python3
"""Verify generated Java declarations, exact C signatures, and a real JNI load."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def run(args, **kwargs):
    return subprocess.run([str(arg) for arg in args], text=True, capture_output=True,
                          timeout=120, **kwargs)


class JavaCodegen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="xbind-java-", dir=ARGS.work)
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)

    def good(self, result):
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result.stdout

    def write(self, name, text):
        path = self.path / name
        path.write_text(text, encoding="utf-8")
        return path

    def spec(self, fields, library="fixture"):
        return self.write("fixture.xbind", 'local x = require("lxbind")\n'
                          f'return x.library{{name="{library}",' + fields + '}\n')

    def emit(self, mode, spec):
        return run([ARGS.cli, mode, spec])

    def generated(self, mode, spec):
        output = self.good(self.emit(mode, spec))
        self.assertEqual(output, self.good(self.emit(mode, spec)))
        return output

    def check_headers(self, spec, include):
        source = self.write("check.cpp", self.generated("--emit-check", spec))
        return run([ARGS.cxx, "-std=c++20", "-fsyntax-only", f"-I{include}", source])

    def jdk(self):
        java_home = os.environ.get("JAVA_HOME")
        candidates = [Path(java_home).expanduser()] if java_home else []
        if javac := shutil.which("javac"):
            candidates.append(Path(javac).resolve().parent.parent)
        candidates += sorted(Path("/usr/lib/jvm").glob("*"))
        executable = ".exe" if os.name == "nt" else ""
        for home in candidates:
            java = home / "bin" / ("java" + executable)
            javac = home / "bin" / ("javac" + executable)
            include = home / "include"
            platform = include / sys.platform
            if all(p.is_file() for p in (java, javac, include / "jni.h", platform / "jni_md.h")):
                return java, javac, include, platform
        self.skipTest("JDK with java, javac, and JNI headers is unavailable (set JAVA_HOME)")

    def compile_bindings(self, spec, native, class_name, qualified, library, jdk):
        _, javac, include, platform = jdk
        self.good(self.check_headers(spec, native.parent))
        cls = self.write(class_name + ".java", self.generated("--emit-java-class", spec))
        glue = self.write(library + ".cpp", self.generated("--emit-java", spec))
        self.good(run([javac, "-encoding", "UTF-8", "-h", self.path, "-d", self.path, cls]))
        jni_header = self.path / (qualified.replace(".", "_") + ".h")
        self.assertTrue(jni_header.is_file(), f"javac did not generate {jni_header.name}")
        native_obj = self.path / (library + "_impl.o")
        self.good(run([ARGS.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-fPIC",
                       "-c", native, "-o", native_obj]))
        prefix, suffix = (("", ".dll") if os.name == "nt" else
                          ("lib", ".dylib") if sys.platform == "darwin" else ("lib", ".so"))
        linker_mode = "-dynamiclib" if sys.platform == "darwin" else "-shared"
        self.good(run([ARGS.cxx, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fPIC", linker_mode,
                       f"-I{include}", f"-I{platform}", f"-I{native.parent}", "-include", jni_header,
                       glue, native_obj, "-o", self.path / (prefix + library + suffix)]))

    def execute(self, jdk, main):
        java, javac, _, _ = jdk
        self.good(run([javac, "-encoding", "UTF-8", "-cp", self.path, "-d", self.path, main]))
        result = run([java, "-Xcheck:jni", f"-Djava.library.path={self.path}", "-cp", self.path, "Main"])
        self.good(result)
        self.assertNotIn("WARNING in native method", result.stdout + result.stderr)

    def test_artifacts_and_companion_probe_without_jdk(self):
        hello = ARGS.root / "examples/hello"
        spec = hello / "hello.xbind"
        stubs = self.generated("--emit-java", spec)
        cls = self.generated("--emit-java-class", spec)
        for line in ("#include <jni.h>", '#include "hello.h"',
                     'extern "C" JNIEXPORT jint JNICALL Java_stone_hello_Hello_hello_1add',
                     "JNIEXPORT jdouble JNICALL Java_stone_hello_Hello_hello_1scale",
                     "JNIEXPORT jstring JNICALL Java_stone_hello_Hello_hello_1greet",
                     "(::hello_greet)(p0)", "if (arg0 && !xb_get_string"):
            self.assertIn(line, stubs)
        for line in ("package stone.hello;", "public final class Hello",
                     'java.lang.System.loadLibrary("hello_jni")',
                     "public static native int hello_add(int arg0, int arg1);",
                     "public static native double hello_scale(double arg0, double arg1);",
                     "public static native java.lang.String hello_greet(java.lang.String arg0);"):
            self.assertIn(line, cls)
        self.good(self.check_headers(spec, hello))

        edge = self.spec('''headers={"edge.h"}, targets={x.target("Java", {
  package="edge_name.inner", class="Edge_Type", typedefs={x.typedef("int", "long")},
})}, typedefs={x.typedef("int", "incorrect")},
functions={x.func("echo_it", {returns="int", params={x.param("value", "int")}})}''')
        self.assertIn("JNIEXPORT jlong JNICALL Java_edge_1name_inner_Edge_1Type_echo_1it",
                      self.generated("--emit-java", edge))
        self.assertIn("native long echo_it(long arg0);", self.generated("--emit-java-class", edge))
        for decl in ("double echo_it(int);", "int echo_it(unsigned int);", "int echo_it(int, ...);"):
            with self.subTest(decl=decl):
                self.write("edge.h", decl + "\n")
                result = self.check_headers(edge, self.path)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("XBind signature mismatch: echo_it", result.stderr)

    def test_hello_executes_with_real_jni(self):
        jdk = self.jdk()
        hello = ARGS.root / "examples/hello"
        self.compile_bindings(hello / "hello.xbind", hello / "hello.c", "Hello",
                              "stone.hello.Hello", "hello_jni", jdk)
        self.compile_bindings(ARGS.root / "Dogfooding.xbind", ARGS.root / "xbind.c", "Dogfooding",
                              "stone.dogfooding.Dogfooding", "dogfooding_jni", jdk)
        main = self.write("Main.java", r'''
import stone.hello.Hello;
import stone.dogfooding.Dogfooding;
public class Main {
    static void check(boolean ok) {
        if (!ok) throw new AssertionError("wrong Hello result");
    }

    static void rejects(String text) {
        try {
            Hello.hello_greet(text);
            throw new AssertionError("invalid input accepted");
        } catch (IllegalArgumentException expected) {}
    }

    public static void main(String[] args) {
        check(Hello.hello_add(19, 23) == 42);
        check(Hello.hello_scale(2.5, 4) == 10);
        check(Hello.hello_greet(null).equals("world"));
        check(Hello.hello_greet("").equals(""));
        String greeting = "visiteur \u00e9 \u6f22 \ud83d\ude00";
        check(Hello.hello_greet(greeting).equals(greeting));
        rejects("embedded\000NUL");
        rejects("unpaired\ud800");
        check(Dogfooding.xbind_status_string(0).equals("ok"));
        check(Dogfooding.xbind_target_count() > 0);
        check(Dogfooding.xbind_target_at(9999) == 0);
        check(Dogfooding.xbind_find_target("Java") != 0);
    }
}
''')
        self.execute(jdk, main)

    def test_scalar_pointer_and_string_edges_with_real_jni(self):
        jdk = self.jdk()
        self.write("edge.h", '''#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int64_t count_t;
count_t echo_count(count_t value);
int narrow(int value);
float echo_float(float value);
bool flip(bool value);
const char *choose(const char *first, const char *second);
const char *required(void);
const char *invalid(void);
bool external_utf8(const char *value);
const int *find_handle(bool found);
bool is_handle(const int *value);
void observe_handle(const int *value);
uint64_t unsigned_max(void);
#ifdef __cplusplus
}
#endif
''')
        native = self.write("edge.c", r'''#include "edge.h"
#include <string.h>
count_t echo_count(count_t value) { return value; }
int narrow(int value) { return value; }
float echo_float(float value) { return value; }
bool flip(bool value) { return !value; }
const char *choose(const char *first, const char *second) { return first ? first : second; }
const char *required(void) { return 0; }
const char *invalid(void) { return "\xe2\x82"; }
bool external_utf8(const char *value) { return !strcmp(value, "\xf0\x9f\x98\x80"); }
static const int handle = 7;
const int *find_handle(bool found) { return found ? &handle : 0; }
bool is_handle(const int *value) { return value == &handle && *value == 7; }
void observe_handle(const int *value) { (void)value; }
uint64_t unsigned_max(void) { return UINT64_MAX; }
''')
        spec = self.spec('''headers={"edge.h"}, targets={x.target("Java", {
  package="edge_name.inner", class="Edge_Type", typedefs={
    x.typedef("count_t", "long"), x.typedef("int", "long"), x.typedef("float", "double"),
  },
})}, typedefs={
  x.typedef("count_t", "unsupported"), x.typedef("uint64_t", "long"),
  x.typedef("const int *", "opaque", {ownership="borrowed"}),
}, functions={
  x.func("echo_count", {returns="count_t", params={x.param("value","count_t")}}),
  x.func("narrow", {returns="int", params={x.param("value","int")}}),
  x.func("echo_float", {returns="float", params={x.param("value","float")}}),
  x.func("flip", {returns="bool", params={x.param("value","_Bool")}}),
  x.func("choose", {returns="const char *", nullable=true, params={
    x.param("first","const char *", {nullable=true}), x.param("second","const char *", {nullable=true}),
  }}),
  x.func("required", {returns="const char *"}),
  x.func("invalid", {returns="const char *"}),
  x.func("external_utf8", {returns="bool", params={x.param("value","const char *")}}),
  x.func("find_handle", {returns="const int *", nullable=true, params={x.param("found","bool")}}),
  x.func("is_handle", {returns="bool", params={x.param("value","const int *")}}),
  x.func("observe_handle", {params={x.param("value","const int *", {nullable=true})}}),
  x.func("unsigned_max", {returns="uint64_t"}),
}''', library="edge")
        self.compile_bindings(spec, native, "Edge_Type", "edge_name.inner.Edge_Type", "edge_jni", jdk)
        main = self.write("Main.java", r'''
import edge_name.inner.Edge_Type;
public class Main {
    static void check(boolean ok) {
        if (!ok) throw new AssertionError("wrong JNI result");
    }
    static void rejects(Class<? extends RuntimeException> kind, Runnable call) {
        try {
            call.run();
        } catch (RuntimeException caught) {
            if (kind.isInstance(caught)) return;
            throw caught;
        }
        throw new AssertionError("expected " + kind.getName());
    }
    public static void main(String[] args) {
        check(Edge_Type.echo_count(Long.MIN_VALUE) == Long.MIN_VALUE);
        check(Edge_Type.echo_count(Long.MAX_VALUE) == Long.MAX_VALUE);
        check(Edge_Type.narrow(-7) == -7);
        rejects(IllegalArgumentException.class, () -> Edge_Type.narrow(Long.MAX_VALUE));
        check(Edge_Type.echo_float(2.5) == 2.5);
        check(Double.isNaN(Edge_Type.echo_float(Double.NaN)));
        rejects(IllegalArgumentException.class, () -> Edge_Type.echo_float(Double.MAX_VALUE));
        check(Edge_Type.flip(false) && !Edge_Type.flip(true));
        check(Edge_Type.choose(null, null) == null);
        check(Edge_Type.choose(null, "second").equals("second"));
        check(Edge_Type.choose("", "second").equals(""));
        rejects(IllegalArgumentException.class, () -> Edge_Type.choose("first", "\000"));
        rejects(IllegalStateException.class, Edge_Type::required);
        rejects(IllegalStateException.class, Edge_Type::invalid);
        rejects(NullPointerException.class, () -> Edge_Type.external_utf8(null));
        check(Edge_Type.external_utf8("\ud83d\ude00"));
        check(Edge_Type.find_handle(false) == 0);
        long handle = Edge_Type.find_handle(true);
        check(handle != 0 && Edge_Type.is_handle(handle));
        rejects(IllegalArgumentException.class, () -> Edge_Type.is_handle(0));
        Edge_Type.observe_handle(0);
        Edge_Type.observe_handle(handle);
        rejects(ArithmeticException.class, Edge_Type::unsigned_max);
    }
}
''')
        self.execute(jdk, main)

    def test_unsupported_manifests_emit_nothing_without_jdk(self):
        cases = [
            ('targets={x.target("Lua")},functions={x.func("ok")}', "does not select Java"),
            ('targets={x.target("Java",{abi="system"})},functions={x.func("ok")}', "require the C ABI"),
            ('functions={x.func("alias",{calling_convention="system"})}', "require the C ABI"),
            ('targets={x.target("Java",{package="bad..name"})},functions={x.func("ok")}',
             "invalid Java package name"),
            ('targets={x.target("Java",{class="int"})},functions={x.func("ok")}', "invalid Java class name"),
            ('targets={x.target("Java")}', "inventory-only"),
            ('functions={x.func("alias",{symbol="other"})}', "binary symbol overrides"),
            ('functions={x.func("unknown",{returns="unknown_t"})}', "unmapped Java type"),
            ('functions={x.func("buf",{returns="char *",ownership="out_string"})}', "out-buffer"),
            ('functions={x.func("buf",{returns="void *",ownership="owned"})}', "unmanaged single pointer"),
            ('functions={x.func("bytes",{returns="const unsigned char *"})}', "pointer-length contract"),
            ('functions={x.func("str",{params={x.param("ptr","char *")}})}', "borrowed const char *"),
            ('functions={x.func("str",{returns="const char *",encoding="utf-16"})}',
             "unsupported Java string encoding"),
            ('functions={x.func("getClass")}', "unsupported Java method name"),
            ('typedefs={x.typedef("int","vector")},functions={x.func("number",{returns="int"})}',
             "unsupported Java native type"),
        ]
        for mode in ("--emit-java", "--emit-java-class"):
            for fields, diagnostic in cases:
                with self.subTest(mode=mode, fields=fields):
                    target = "" if fields.startswith("targets=") else 'targets={x.target("Java")},'
                    result = self.emit(mode, self.spec('headers={"edge.h"},' + target + fields))
                    self.assertNotEqual(result.returncode, 0)
                    self.assertEqual(result.stdout, "")
                    self.assertIn(diagnostic, result.stderr)
            result = self.emit(mode, self.spec('targets={x.target("Java")},functions={x.func("ok")}'))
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
