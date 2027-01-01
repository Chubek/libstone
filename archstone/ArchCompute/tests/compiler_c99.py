import ctypes as C
import random
import subprocess
import sys
import tempfile
from pathlib import Path

from archcompute import Engine, Options, U32


SOURCE = """computeir 1
input 2:a-name u32 37
let asum sum 2:a-name
input b.name u32 37
input scalar u32 1
let add add 2:a-name b.name
let sub sub 2:a-name b.name
let mul mul add sub
let and and mul b.name
let or or and 2:a-name
let xor xor or b.name
let min min xor mul
let max max min 2:a-name
let total sum max
let combined add total scalar
output combined
output max
output min
output xor
output or
output and
output mul
output sub
output add
output 2:a-name
output asum
output total
"""
INPUTS = {"2:a-name": 37, "b.name": 37, "scalar": 1}
OUTPUTS = {"combined": 1, **dict.fromkeys(
    ["max", "min", "xor", "or", "and", "mul", "sub", "add", "2:a-name"], 37),
    "asum": 1, "total": 1}
WORD = C.c_uint32
WORD_PTR = C.POINTER(WORD)


def emit(compiler, path, source):
    path.write_text(source)
    return subprocess.run([compiler, str(path)], capture_output=True, check=False)


def build_runner(cc, directory, name, header, inputs, outputs, workspace):
    (directory / "kernel.h").write_bytes(header)
    checks = [
        f"ARCHCOMPUTE_C99_V1_INPUTS == {len(inputs)}",
        f"ARCHCOMPUTE_C99_V1_OUTPUTS == {len(outputs)}",
        f"ARCHCOMPUTE_C99_V1_WORKSPACE_WORDS == {workspace}",
    ]
    for direction, ports in (("INPUT", inputs), ("OUTPUT", outputs)):
        checks.extend(f"ARCHCOMPUTE_C99_V1_{direction}_{i}_WORDS == {count}"
                      for i, count in enumerate(ports.values()))
    driver = directory / "runner.c"
    driver.write_text(
        '#include "kernel.h"\n'
        'int run(const uint32_t *const *inputs, uint32_t *const *outputs, uint32_t *scratch) {\n'
        f'    if (!({" && ".join(checks)})) return 1;\n'
        '    archcompute_u32_c99_buffers_v1 buffers = {inputs, outputs, scratch};\n'
        '    archcompute_u32_c99_run_v1(&buffers);\n'
        '    return 0;\n'
        '}\n')
    library = directory / name
    subprocess.run([cc, "-std=c99", "-pedantic-errors", "-Wall", "-Wextra", "-Werror",
                    "-O2", "-fPIC", "-shared", str(driver), "-o", str(library)], check=True)
    # This process loads only native code it just compiled from the fixed test
    # fixtures. Loading native code is outside the product compiler API.
    runner = C.CDLL(str(library)).run
    runner.argtypes = [C.POINTER(WORD_PTR), C.POINTER(WORD_PTR), WORD_PTR]
    runner.restype = C.c_int
    return runner


def differential(engine, runner, source, bindings, outputs, workspace):
    input_words = [(WORD * len(words))(*words) for words in bindings.values()]
    output_words = [(WORD * count)() for count in outputs.values()]
    inputs = (WORD_PTR * len(input_words))(*(C.cast(words, WORD_PTR) for words in input_words))
    result = (WORD_PTR * len(output_words))(*(C.cast(words, WORD_PTR) for words in output_words))
    scratch = (WORD * (workspace + 2))()
    scratch[0], scratch[-1] = 123, 456
    scratch_ptr = C.cast(C.byref(scratch, C.sizeof(WORD)), WORD_PTR) if workspace else None
    rc = runner(inputs, result, scratch_ptr)
    assert rc == 0
    assert scratch[0] == 123 and scratch[-1] == 456
    expected = engine.run(source, bindings, Options(only_resource="cpu.scalar", tile_words=7))["outputs"]
    for name, words in zip(outputs, output_words):
        assert (U32, tuple(words)) == expected[name], (name, tuple(words), expected[name])
    return sum(outputs.values())


def main(compiler, cc):
    comparisons = 0
    with tempfile.TemporaryDirectory() as tmp, Engine() as engine:
        directory = Path(tmp)
        path = directory / "program.acir"
        artifact = emit(compiler, path, SOURCE)
        assert artifact.returncode == 0, artifact.stderr
        assert b"2:a-name" not in artifact.stdout and b"b.name" not in artifact.stdout
        repeat = emit(compiler, directory / "elsewhere.acir", SOURCE)
        assert repeat.returncode == 0 and artifact.stdout == repeat.stdout
        workspace = 8 * 37 + 3
        runner = build_runner(cc, directory, "graph.so", artifact.stdout, INPUTS, OUTPUTS, workspace)
        rng = random.Random(195)
        boundary = [0, 1, 0x7fffffff, 0x80000000, 0xfffffffe, 0xffffffff]
        for trial in range(32):
            bindings = {name: [rng.getrandbits(32) for _ in range(count)]
                        for name, count in INPUTS.items()}
            bindings["2:a-name"][:6] = boundary
            bindings["b.name"][:6] = boundary[trial % 6:] + boundary[:trial % 6]
            comparisons += differential(engine, runner, SOURCE, bindings, OUTPUTS, workspace)

        identity = "computeir 1\ninput a u32 3\noutput a\n"
        artifact = emit(compiler, path, identity)
        assert artifact.returncode == 0, artifact.stderr
        runner = build_runner(cc, directory, "identity.so", artifact.stdout, {"a": 3}, {"a": 3}, 0)
        comparisons += differential(engine, runner, identity, {"a": [0, 7, 0xffffffff]}, {"a": 3}, 0)

        large = "computeir 1\ninput a u32 1\n" + "".join(
            f"let v{i} max a a\n" for i in range(255))
        large_outputs = "output a\n" + "".join(f"output v{i}\n" for i in range(255))
        artifact = emit(compiler, path, large + large_outputs)
        assert artifact.returncode == 0, artifact.stderr
        assert b"ARCHCOMPUTE_C99_V1_OUTPUT_255_WORDS" in artifact.stdout

        huge = "computeir 1\ninput a u32 16777216\nlet b mul a a\n"
        artifact = emit(compiler, path, huge + "output b\n")
        assert artifact.returncode == 0, artifact.stderr
        for source, diagnostic in (
            ("computeir 1\ninput a f32 1\noutput a\n", b"supports only u32"),
            ("computeir 1\ninput a u32 1\nlet b add a x\noutput b\n", b"unknown value"),
            (large + "let extra sum a\n" + large_outputs, b"node limit"),
            (huge + "let c sum b\noutput c\n", b"workspace limit"),
        ):
            rejected = emit(compiler, path, source)
            assert rejected.returncode == 1 and not rejected.stdout, rejected
            assert diagnostic in rejected.stderr, rejected.stderr
    print(f"{comparisons} generated C99 words matched cpu.scalar; deterministic headers and limits passed")


if __name__ == "__main__":
    main(*sys.argv[1:])
