"""Integration probe for an installed Cephyr driver (pass the executable as argv[1])."""
import subprocess
import sys
import tempfile
from pathlib import Path

from profile import HERE, generate


def check(driver, folder, profile, kernel, triple, expected_error=None):
    source = folder / "consumer.c"
    source.write_text(f"#pragma cephyr millstone_require {kernel}\nint consumer;\n")
    result = subprocess.run([driver, "-CX", str(folder / f"{profile}.ccamr"),
                             f"--target={triple}", "-fsyntax-only", str(source)],
                            capture_output=True, text=True)
    if expected_error is None:
        result.check_returncode()
    elif result.returncode == 0 or expected_error not in result.stderr:
        raise RuntimeError(f"expected {expected_error}: {result.stderr}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        for profile in ("keys", "tty_harness"):
            generate(HERE / "Millstone.toml", profile, folder)
        driver = sys.argv[1]
        check(driver, folder, "keys", "utf8", "x86_64-linux-gnu")
        check(driver, folder, "keys", "termutils", "x86_64-linux-gnu", "millstone.require")
        check(driver, folder, "tty_harness", "termkey", "riscv64-unknown-elf", "millstone.target")
