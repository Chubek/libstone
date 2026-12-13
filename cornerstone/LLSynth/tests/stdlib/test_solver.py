"""Exercise the Solver stdlib and generation-time solve blocks."""

import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest


LLS = Path(__file__).resolve().parents[2]
DRIVER = LLS / "scripts" / "llsynth.pl"
BUILD = os.getenv("LLSYNTH_SOLVER_BUILD")

RUNTIME_SOURCE = r'''.language "Runtime solver"
.import std.Solver as Solver
.exception !Mismatch "solver replies differed"
.skip /[\r\n]+/
.token LINE: String = /[^\r\n]+/
.rule Start
'syntax: backend:LINE script:LINE EOF
'semantics:
if $backend == "default" { return Solver:run($script); }
if $backend == "repeat" {
    let first = Solver:run($script);
    let second = Solver:run($script);
    require first == second else Throw(!Mismatch);
    return second;
}
return Solver:runWithBackend($script, $backend);
.end
'''

SOLVE_SOURCE = r'''.language "Generation-time solver"
.import std.Solver
.exception !Mismatch "expected an empty transcript"
.solve answers
; Solver statements and comments are passed through to the backend.
(set-logic QF_BV)
(declare-const x (_ BitVec 4))
(assert (= x #xf))
(check-sat)
(push 1)
(assert (= (bvadd x #x1) #x1))
(check-sat)
(pop 1)
(check-sat)
(echo "ready; ""quoted""")
.end
.solve silent using headstone
(set-logic QF_UF)
.end
.rule Start
'syntax: EOF
'semantics:
require silent() == "" else Throw(!Mismatch);
return answers();
.end
'''

SAT_SEQUENCE = (
    "(set-logic QF_BV) (declare-const x (_ BitVec 4)) (assert (= x #xf)) "
    "(check-sat) (push 1) (assert (= (bvadd x #x1) #x1)) (check-sat) "
    "(pop 1) (check-sat)"
)
TRANSCRIPT = "sat\nunsat\nsat\n"
FROZEN_TRANSCRIPT = TRANSCRIPT + '"ready; ""quoted"""\n'


def compiler(name, default):
    command = shlex.split(os.getenv(name, default))
    return command if command and shutil.which(command[0]) else None


class SolverTests(unittest.TestCase):
    build = Path(BUILD).resolve() if BUILD else None

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)

    def call(self, *args, text="", env=None, ok=True):
        result = subprocess.run(args, cwd=self.work, input=text, env=env,
                                text=True, capture_output=True, timeout=90)
        if ok:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
        return result

    def generate(self, source, *args, **kwargs):
        path = self.work / "input.llsynth"
        path.write_text(source, encoding="utf-8")
        return self.call("perl", DRIVER, "--mode=interpret", *args, path, **kwargs)

    def test_import_needs_no_bridge_at_generation(self):
        self.generate(RUNTIME_SOURCE, "-T", "python3", "-o", "tool.py", "--depfile", "tool.d")
        self.assertIn(str(LLS / "stdlib" / "Solver.llsynth"), (self.work / "tool.d").read_text())

    def test_import_type_check(self):
        source = RUNTIME_SOURCE.replace("Solver:run($script)", "Solver:run(42)")
        result = self.generate(source, "--check", ok=False)
        self.assertIn("type mismatch", result.stderr)

    def native_build(self):
        cls = type(self)
        if cls.build is None:
            if not shutil.which("cmake") or not compiler("CXX", "c++"):
                self.skipTest("the Solver bridge requires CMake and a C++17 compiler")
            temporary = tempfile.TemporaryDirectory()
            cls.addClassCleanup(temporary.cleanup)
            build = Path(temporary.name)
            self.call("cmake", "-S", LLS / "stdlib/solver", "-B", build,
                      f"-DCMAKE_LIBRARY_OUTPUT_DIRECTORY={build / 'lib'}",
                      f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={build / 'bin'}")
            self.call("cmake", "--build", build, "--parallel", "2")
            cls.build = build
        return cls.build

    def generation_env(self):
        bindir = self.native_build() / "bin"
        self.assertTrue((bindir / "llsynth-solver").is_file(), str(bindir))
        env = os.environ.copy()
        env["PATH"] = os.pathsep.join((str(bindir), env["PATH"]))
        return env

    def runtime_tools(self):
        libdir = self.native_build() / "lib"
        self.assertTrue((libdir / "libllsynth_solver.so").is_file(), str(libdir))
        env = os.environ.copy()
        env["LLSYNTH_LIBRARY_PATH"] = str(libdir)
        for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
            env[key] = os.pathsep.join(filter(None, (str(libdir), env.get(key))))
        self.generate(RUNTIME_SOURCE, "-T", "python3", "-o", "tool.py")
        yield (sys.executable, "tool.py"), env
        cc = compiler("CC", "cc")
        if cc:
            self.generate(RUNTIME_SOURCE, "-T", "c11", "--split", "all", "-o", "tool.c")
            self.call(*cc, "-std=c11", "-pedantic-errors", *sorted(self.work.glob("*.c")),
                      "-L", libdir, "-lllsynth_solver", "-lm", "-o", "tool")
            yield (self.work / "tool",), env

    def test_runtime_transcript_and_empty_success(self):
        cases = [
            ("default", SAT_SEQUENCE, TRANSCRIPT),
            ("repeat", SAT_SEQUENCE, TRANSCRIPT),
            ("headstone", "(set-option :produce-models true) (set-logic QF_UF) "
             "(declare-const x Bool) (assert x) (check-sat) (get-value (x))", "sat\n((x true))\n"),
            ("default", "(set-logic QF_UF)", ""),
        ]
        for tool, env in self.runtime_tools():
            for backend, script, expected in cases:
                with self.subTest(tool=tool, backend=backend, script=script):
                    result = self.call(*tool, text=f"{backend}\n{script}\n", env=env)
                    self.assertEqual((result.stdout, result.stderr), (expected + "\n", ""))

    def test_runtime_errors_use_solver_exception(self):
        for tool, env in self.runtime_tools():
            for backend, script in [("default", "(check-sat"), ("not-a-solver", "(check-sat)")]:
                with self.subTest(tool=tool, backend=backend):
                    result = self.call(*tool, text=f"{backend}\n{script}\n", env=env, ok=False)
                    self.assertEqual(result.stdout, "")
                    self.assertIn("SMT solver:", result.stderr)

    @unittest.skipUnless(os.name == "posix", "external backends require POSIX process support")
    def test_external_backend_preserves_unknown_and_reports_process_failure(self):
        for name, script in {
            "z3": 'read logic; read query; test "$query" = "(check-sat)" || exit 3\n'
                  "printf 'unknown\\n'\n",
            "cvc5": "printf 'backend failure\\n' >&2\nexit 7\n",
        }.items():
            path = self.work / name
            path.write_text("#!/bin/sh\n" + script, encoding="utf-8")
            path.chmod(0o755)
        for tool, env in self.runtime_tools():
            with self.subTest(tool=tool):
                env["PATH"] = str(self.work)
                script = "(set-logic QF_UF) (check-sat)"
                result = self.call(*tool, text=f"z3\n{script}\n", env=env)
                self.assertEqual((result.stdout, result.stderr), ("unknown\n\n", ""))
                result = self.call(*tool, text=f"cvc5\n{script}\n", env=env, ok=False)
                self.assertEqual(result.stdout, "")
                self.assertIn("SMT solver:", result.stderr)
                self.assertIn("backend failure", result.stderr)
                env["PATH"] = str(self.work / "empty")
                result = self.call(*tool, text=f"cvc5\n{script}\n", env=env, ok=False)
                self.assertIn("cvc5 executable not found on PATH", result.stderr)

    @unittest.skipUnless(os.name == "posix", "external backends require POSIX process support")
    def test_external_solver_rejects_file_commands_before_launch(self):
        test_solver = self.work / "z3"
        test_solver.write_text("#!/bin/sh\nprintf 'unexpected launch' >&2\nexit 7\n",
                               encoding="utf-8")
        test_solver.chmod(0o755)
        for tool, env in self.runtime_tools():
            env["PATH"] = str(self.work)
            for script in ('(include "file.smt2")',
                           '(set-option :regular-output-channel "file.smt2")',
                           '(set-option :trace true)'):
                with self.subTest(tool=tool, script=script):
                    result = self.call(*tool, text=f"z3\n{script}\n", env=env, ok=False)
                    self.assertIn("SMT solver:", result.stderr)
                    self.assertNotIn("unexpected launch", result.stderr)

    def test_installed_external_backends_match_headstone(self):
        backends = [name for name in ("z3", "cvc5") if shutil.which(name)]
        if not backends:
            self.skipTest("put z3 or cvc5 on PATH to test the external solvers")
        for tool, env in self.runtime_tools():
            for backend in backends:
                with self.subTest(tool=tool, backend=backend):
                    result = self.call(*tool, text=f"{backend}\n{SAT_SEQUENCE}\n", env=env)
                    self.assertEqual((result.stdout, result.stderr), (TRANSCRIPT + "\n", ""))

    def test_generation_embeds_transcript(self):
        generation_env = self.generation_env()
        self.generate(SOLVE_SOURCE, "--check", env=generation_env)
        self.generate(SOLVE_SOURCE, "-T", "python3", "-o", "frozen.py", env=generation_env)
        runtime_env = {"PATH": str(self.work)}
        result = self.call(sys.executable, "frozen.py", env=runtime_env)
        self.assertEqual((result.stdout, result.stderr), (FROZEN_TRANSCRIPT + "\n", ""))
        cc = compiler("CC", "cc")
        if cc:
            libdir = self.native_build() / "lib"
            self.generate(SOLVE_SOURCE, "-T", "c11", "-o", "frozen.c", env=generation_env)
            self.call(*cc, "-std=c11", "frozen.c", "-L", libdir, "-lllsynth_solver",
                      "-lm", "-o", "frozen")
            result = self.call(self.work / "frozen", env={
                **runtime_env, "LD_LIBRARY_PATH": str(libdir), "DYLD_LIBRARY_PATH": str(libdir),
            })
            self.assertEqual((result.stdout, result.stderr), (FROZEN_TRANSCRIPT + "\n", ""))

    @unittest.skipUnless(os.name == "posix", "external backends require POSIX process support")
    def test_generation_selects_external_backend(self):
        env = self.generation_env()
        env["PATH"] = os.pathsep.join((str(self.work), env["PATH"]))
        solver = self.work / "z3"
        solver.write_text("#!/bin/sh\nprintf 'unknown\\n'\n", encoding="utf-8")
        solver.chmod(0o755)
        source = SOLVE_SOURCE.replace(".solve answers", ".solve answers using z3")
        self.generate(source, "-T", "python3", "-o", "frozen.py", env=env)
        result = self.call(sys.executable, "frozen.py", env={"PATH": str(self.work / "empty")})
        self.assertEqual((result.stdout, result.stderr), ("unknown\n\n", ""))

    def test_check_runs_block_and_reports_solver_error(self):
        env = self.generation_env()
        source = SOLVE_SOURCE.replace("(check-sat)", "(not-a-command)", 1)
        result = self.generate(source, "--check", env=env, ok=False)
        self.assertIn("input.llsynth", result.stderr)
        self.assertIn("not-a-command", result.stderr)

    def test_check_rejects_unknown_solve_backend(self):
        source = SOLVE_SOURCE.replace(".solve answers", ".solve answers using not-a-solver")
        result = self.generate(source, "--check", ok=False)
        self.assertIn("input.llsynth", result.stderr)
        self.assertIn("using headstone|z3|cvc5", result.stderr)


if __name__ == "__main__":
    unittest.main()
