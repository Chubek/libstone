#!/usr/bin/env python3
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()

with tempfile.TemporaryDirectory() as work:
    directory = pathlib.Path(work)
    store = directory / "store"
    source = directory / "source.rpn"

    def run(command, *args):
        return subprocess.check_output([exe, command, store, *args], text=True)

    def compile_ir(width, expression, *args):
        source.write_text(f"rpn1 {width} 1\n{expression}\n", encoding="ascii")
        capsule = run("compile", source, *args).strip()
        inspection = run("inspect", capsule)
        digest = inspection.splitlines()[-1].split()[1]
        output = directory / capsule
        run("get", digest, output)
        return capsule, inspection, output.read_text(encoding="ascii")

    cases = (
        (8, "x0 250 add 5 sub 13 add", "x0\n2\nadd"),
        (8, "x0 2 sub 5 add", "x0\n253\nsub"),
        (8, "3 x0 1 4 add sub add", "x0\n2\nsub"),
        (32, "x0 4294967295 sub 1 sub", "x0"),
    )
    for width, expression, expected in cases:
        capsule, inspection, ir = compile_ir(width, expression)
        assert ir == f"rpn1 {width} 1\n{expected}\n", ir
        assert f'proven scope="universal affine equality modulo 2^{width}"' in inspection, inspection
        assert run("replay", capsule).splitlines()[0] == capsule

    # Subtraction is ordered; a constant left operand is not an offset.
    _, _, ir = compile_ir(8, "3 x0 7 sub sub")
    assert ir == "rpn1 8 1\n3\nx0\n7\nsub\nsub\n"

    _, _, ir = compile_ir(8, cases[0][1], "--profile", "1", "retain")
    assert ir == "rpn1 8 1\nx0\n250\nadd\n5\nsub\n13\nadd\n"

    # The same rewrite on a nonlinear expression still requires validation.
    _, inspection, ir = compile_ir(8, "x0 x0 mul 7 add 5 sub")
    assert 'bounded scope="all inputs of recorded u8 signature only"' in inspection, inspection
    assert ir == "rpn1 8 1\nx0\nx0\nmul\n7\nadd\n5\nsub\n"
