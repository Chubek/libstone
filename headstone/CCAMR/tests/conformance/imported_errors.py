"""Compare uncaught binary-chunk diagnostics, including debug-stripped frames."""
import pathlib
import shutil
import subprocess
import sys
import tempfile


def main(driver):
    lua = shutil.which("lua5.4")
    luac = shutil.which("luac5.4")
    if not lua or not luac:
        print("SKIP: requires lua5.4 and luac5.4")
        return 77
    corpus = pathlib.Path(__file__).resolve().parent / "corpus"
    with tempfile.TemporaryDirectory() as work:
        chunk = pathlib.Path(work) / "chunk"
        for name in ("12-bitwise", "18-error-runtime", "41-errors", "50-error-arity"):
            for flags in ([], ["-s"]):
                subprocess.run([luac, *flags, "-o", chunk, corpus / (name + ".lua")], check=True)
                expected = subprocess.run(["lua5.4", chunk], executable=lua, capture_output=True)
                actual = subprocess.run([driver, chunk], capture_output=True)
                if (expected.returncode != 1 or actual.returncode != 1 or
                        expected.stdout != actual.stdout or expected.stderr != actual.stderr):
                    print(name, flags, "\nexpected:", expected, "\nactual:", actual)
                    return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
