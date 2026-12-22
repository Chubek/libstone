#!/usr/bin/env python3
"""Compare independent CCAMR and VMWeave executions with integer arithmetic."""

import random
import subprocess
import sys
import tempfile
from pathlib import Path


def run(*args):
    result = subprocess.run(args, text=True, capture_output=True, check=False)
    if result.returncode:
        raise RuntimeError(f"{args!r}: exit {result.returncode}\n{result.stderr}")
    return result.stdout.strip()


def expression(rng, depth):
    if not depth or rng.randrange(4) == 0:
        value = rng.randint(-9, 9)
        return str(value), value
    left, a = expression(rng, depth - 1)
    right, b = expression(rng, depth - 1)
    op = rng.choice(("+", "-", "*"))
    value = a + b if op == "+" else a - b if op == "-" else a * b
    return f"({op} {left} {right})", value


def main():
    frontend, cli, vmweave, cc, examples = sys.argv[1:]
    examples = Path(examples)
    rng = random.Random(0x4D4C564D)
    with tempfile.TemporaryDirectory(prefix="mlvm-differential-") as directory:
        work = Path(directory)
        run(vmweave, "--generate", "-o", str(work), str(examples / "arithmetic_vm.lua"))
        executable = work / "arithmetic_vm"
        run(cc, "-std=c99", "-I", str(work), str(work / "ArithmeticVM.c"),
            str(examples / "arithmetic_vm.c"), "-o", str(executable))
        cases = [("(twice (- 25 6))", 38),
                 ("-9223372036854775808", -(1 << 63))]
        cases.extend(expression(rng, 3) for _ in range(32))
        for index, (source, expected) in enumerate(cases):
            lua = run(frontend, "--lua", source)
            tape = run(frontend, "--tape", source)
            source_file = work / "case.lua"
            artifact = work / "case.mlvm"
            source_file.write_text(lua + "\n", encoding="utf-8")
            run(cli, "compile", str(source_file), "-o", str(artifact))
            run(cli, "verify", str(artifact))
            ccamr = run(cli, "run", str(artifact))
            vm = run(str(executable), tape)
            if ccamr != str(expected) or vm != str(expected):
                raise AssertionError(
                    f"case {index}: {source}: expected {expected}, CCAMR={ccamr}, VMWeave={vm}"
                )
    print(f"verified {len(cases)} deterministic arithmetic cases")


if __name__ == "__main__":
    main()
