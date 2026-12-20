"""End-to-end XBind extension tests. Set XBIND to the built xbind CLI."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import sysconfig
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
DOMBIND = ROOT / "tourchstone/xbind/dombind"
XBIND = os.environ.get("XBIND")


@unittest.skipUnless(XBIND, "set XBIND to the built XBind executable")
class GeneratedBindingTest(unittest.TestCase):
    @unittest.skipUnless(os.environ.get("DOMLUABIND_INCLUDE"),
                         "set DOMLUABIND_INCLUDE to a generated capi.h parent directory")
    def test_lua_extension(self):
        xbind = str(Path(XBIND).resolve())
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            spec = str(HERE / "typus.xbind")
            (path / "glue.cpp").write_bytes(subprocess.check_output(
                [xbind, "--emit-lua", spec]))
            subprocess.run(["cc", "-std=c11", "-fPIC", "-c",
                            str(HERE / "typus_bridge.c"), "-o", str(path / "bridge.o")],
                           check=True)
            flags = subprocess.check_output(
                ["pkg-config", "--cflags", "--libs", "lua5.4"], text=True).split()
            subprocess.run(["c++", "-std=c++20", "-shared", "-fPIC",
                            "-I", os.environ["DOMLUABIND_INCLUDE"], "-I", str(HERE),
                            str(path / "glue.cpp"), str(path / "bridge.o"),
                            "-o", str(path / "typus.so"), *flags], check=True)
            script = HERE.parent / "typus"
            if not script.is_file():
                self.skipTest("Typus executable absent")
            code = ("local t=require('typus'); "
                    "assert(t.typus_run(arg[1], 'normalize', arg[2], 'Add(2,3)', '') == 0); "
                    "assert(t.typus_output():match('^5%s*$')); "
                    "assert(t.typus_run(arg[1], 'verify', arg[2], 'True', 'Int') ~= 0); "
                    "assert(#t.typus_output() > 0)")
            env = dict(os.environ, LUA_CPATH=str(path / "?.so"))
            # Lua -e treats the first non-option argument as a script name.
            subprocess.run(["lua5.4", "-e", code, "--", "/dev/null", str(script),
                            str(HERE.parent / "examples/Peano.typ")],
                           cwd=tmp, env=env, check=True)

    def test_python_extension(self):
        xbind = str(Path(XBIND).resolve())
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            spec = str(HERE / "typus.xbind")
            check = subprocess.check_output([xbind, "--emit-check", spec])
            (path / "check.cpp").write_bytes(check)
            subprocess.run(["c++", "-std=c++20", "-fsyntax-only", "-I", str(HERE),
                            str(path / "check.cpp")], check=True)
            glue = subprocess.check_output([xbind, "--emit-python", spec])
            (path / "glue.cpp").write_bytes(glue)
            subprocess.run([sys.executable,
                            str(DOMBIND / "dompybind/generate.py"),
                            str(path / "dompybind/capi.h")], check=True)
            subprocess.run(["cc", "-std=c11", "-fPIC", "-c",
                            str(HERE / "typus_bridge.c"), "-o", str(path / "bridge.o")],
                           check=True)
            suffix = sysconfig.get_config_var("EXT_SUFFIX")
            subprocess.run(["c++", "-std=c++20", "-shared", "-fPIC",
                            "-I", tmp, "-I", str(HERE),
                            "-I", sysconfig.get_path("include"), str(path / "glue.cpp"),
                            str(path / "bridge.o"), "-o", str(path / ("typus" + suffix))],
                           check=True)
            script = HERE.parent / "typus"
            book = HERE.parent / "examples/Peano.typ"
            if not script.is_file():
                self.skipTest("Typus executable absent")
            code = (
                "import sys, typus\n"
                "script, book = sys.argv[1:]\n"
                "assert typus.typus_run(script, 'normalize', book, 'Add(2,3)', '') == 0\n"
                "assert typus.typus_output().strip() == '5'\n"
                "assert typus.typus_run(script, 'verify', book, 'True', 'Int') != 0\n"
                "assert typus.typus_output()\n"
            )
            env = dict(os.environ, PYTHONPATH=tmp)
            subprocess.run([sys.executable, "-c", code, str(script), str(book)],
                           cwd=tmp, env=env, check=True)

    def test_ruby_extension(self):
        xbind = str(Path(XBIND).resolve())
        ruby = os.environ.get("RUBY", "ruby")
        script = HERE.parent / "typus"
        book = HERE.parent / "examples/Peano.typ"
        if not script.is_file():
            self.skipTest("Typus executable absent")
        version = subprocess.check_output(
            [ruby, "-e", 'print RUBY_VERSION.split(".").first(2).join(".")'],
            text=True)
        sdk = os.environ.get("RUBY_PKG_CONFIG", f"ruby-{version}")
        flags = shlex.split(subprocess.check_output(
            ["pkg-config", "--cflags", "--libs", sdk], text=True))
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path / "glue.cpp").write_bytes(subprocess.check_output(
                [xbind, "--emit-ruby", str(HERE / "typus.xbind")]))
            generator_env = dict(os.environ, PYTHONPATH=str(DOMBIND / "domqlib"))
            subprocess.run([sys.executable, str(DOMBIND / "domrubybind/generate.py"),
                            str(path / "domrubybind/capi.h")],
                           env=generator_env, check=True)
            subprocess.run(["cc", "-std=c11", "-fPIC", "-c",
                            str(HERE / "typus_bridge.c"), "-o", str(path / "bridge.o")],
                           check=True)
            subprocess.run(["c++", "-std=c++20", "-shared", "-fPIC",
                            "-I", tmp, "-I", str(HERE), str(path / "glue.cpp"),
                            str(path / "bridge.o"), *flags, "-o", str(path / "typus.so")],
                           check=True)
            code = (
                "script, book = ARGV\n"
                "raise unless Typus.typus_run(script, 'normalize', book, 'Add(2,3)', '') == 0\n"
                "raise unless Typus.typus_output.strip == '5'\n"
                "raise unless Typus.typus_run(script, 'verify', book, 'True', 'Int') != 0\n"
                "raise if Typus.typus_output.empty?\n"
            )
            subprocess.run([ruby, "-I", tmp, "-rtypus", "-e", code, "--",
                            str(script), str(book)], cwd=tmp, check=True)


if __name__ == "__main__":
    unittest.main()
