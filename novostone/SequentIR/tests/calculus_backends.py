import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(command):
    return subprocess.check_output(command, text=True, timeout=60)


def check(name, target, actual, expected):
    if actual.splitlines() != [expected, expected]:
        raise AssertionError(f"{name} ({target}): reference = {expected}, generated = {actual!r}")


def main(generator, compiler):
    with tempfile.TemporaryDirectory(prefix="sequentir-calculus-backends-") as work:
        work = Path(work)
        manifest = run([generator, work])
        driver = work / "driver.c"
        driver.write_text(
            "#include <stdio.h>\n"
            "unsigned long seq_calculus_run(void);\n"
            "int main(void) {\n"
            '    printf("%lu\\n", seq_calculus_run());\n'
            '    printf("%lu\\n", seq_calculus_run());\n'
            "    return 0;\n"
            "}\n",
            encoding="ascii",
        )
        python_runner = (
            "import runpy, sys\n"
            "run = runpy.run_path(sys.argv[1])['seq_calculus_run']\n"
            "print(run())\n"
            "print(run())\n"
        )
        cases = manifest.splitlines()
        if not cases:
            raise AssertionError("calculus backend fixture produced no cases")
        for case in cases:
            name, expected = case.split()
            binary = work / "generated"
            run([
                compiler, "-std=c89", "-pedantic-errors", "-Wall", "-Wextra", "-Werror",
                work / f"{name}.c", driver, "-o", binary,
            ])
            check(name, "C89", run([binary]), expected)
            actual = run([sys.executable, "-I", "-c", python_runner, work / f"{name}.py"])
            check(name, "Python 3", actual, expected)
        print(f"{len(cases)} programs matched the calculus interpreter on both targets")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(f"usage: {sys.argv[0]} FIXTURE_GENERATOR C_COMPILER")
    main(os.path.abspath(sys.argv[1]), sys.argv[2])
