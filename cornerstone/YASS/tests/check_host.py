"""Exercise the actual Extens1bl/Tilly bridge (no substitute interpreter)."""
import os
import pathlib
import subprocess
import sys
import tempfile

exe = pathlib.Path(sys.argv[1]).resolve()
root = pathlib.Path(__file__).resolve().parents[1]
profile = root / "profiles/CLIUtilGen.yass"
manifest = """G:Declare(Program, type: CLI, specs: YAML)
{
  $schema: "CLISpecs.schema.json@v1"
  name: "YASS host regression"
};
"""
phases = '\n'.join(f'Host:Call(name: "yass.{p}");'
                   for p in ("parse", "synthesize", "verify", "emit")) + '\n'
trusted = dict(os.environ, TILLY_ALLOW_NATIVE_KERNELS="1")
untrusted = dict(os.environ, TILLY_ALLOW_NATIVE_KERNELS="0")


def run(*args, env=untrusted, ok=True, stdout=None, error=None):
    p = subprocess.run([str(exe), *map(str, args)], env=env, text=True,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=180)
    assert (p.returncode == 0) == ok, (args, p.returncode, p.stdout, p.stderr)
    if stdout is not None:
        assert p.stdout == stdout, (p.stdout, stdout)
    if error is not None:
        assert error in p.stderr, p.stderr
    return p


with tempfile.TemporaryDirectory(prefix="yass-host-") as directory:
    tmp = pathlib.Path(directory)

    def script(name, body):
        path = tmp / f"{name}.tly"
        path.write_text(manifest + body)
        return path

    def reject(name, body, *, env=untrusted, error=None):
        output = tmp / name
        run("generate", profile, output, "--pipeline", script(name, body),
            env=env, ok=False, error=error)
        assert not output.exists(), f"{name}: published on failure"

    if len(sys.argv) == 2:
        # The default pipeline and scalar calls work without kernel permission.
        result = tmp / "default"
        run("generate", profile, result)
        assert (result / "CLIUtilGen").is_file()
        run("kernel", script("scalar", 'Host:Value{42};'), stdout="42\n")
        reject("wrong-order", 'Host:Call(name: "yass.verify");', error="phase")
        reject("incomplete", 'Host:Call(name: "yass.parse");', error="did not complete")
        reject("duplicate", phases + 'Host:Call(name: "yass.emit");', error="phase")
        reject("bad-result", phases + 'Host:Value{0};', error="did not complete")
        reject("bad-type", phases + 'Host:Value{false};')
        reject("late-failure", phases + 'Host:Call(name: "yass.require_equal")'
               '{Host:Value{1}; Host:Value{2};};', error="assertion failed")
        run("kernel", script("missing-callback", 'Host:Call(name: "yass.parse");'),
            ok=False)
    elif sys.argv[2:] == ["--kerncc"]:
        example = root / "examples/popcount.tly"
        run("kernel", example, env=trusted, stdout="8\n")
        run("kernel", root / "examples/crc32.tly", env=trusted, stdout="3421780262\n")
        run("kernel", root / "examples/geometry.tly", "--result", "f64",
            env=dict(trusted, TILLY_KERNIR_LIBRARIES="m"), stdout="2.5\n")

        run("kernel", example, ok=False, error="TILLY_ALLOW_NATIVE_KERNELS")
        imports = 'G:ImportKernel(Bits){kernels.millstone.popcount};\n'
        run("kernel", script("nested", imports +
            'Bits:mulib_popcount_u64{Bits:mulib_popcount_u64{255};};'),
            env=trusted, stdout="1\n")
        run("kernel", script("arity", imports + 'Bits:mulib_popcount_u64{1,2};'),
            env=trusted, ok=False)
        run("kernel", script("type", imports + 'Bits:mulib_popcount_u64{false};'),
            env=trusted, ok=False)
        run("kernel", script("absent", 'G:ImportKernel(X){kernels.millstone.nonexistent_yass_test};'),
            env=trusted, ok=False)
        output = tmp / "kernel-generator"
        run("generate", profile, output, "--pipeline", root / "tilly/KernelPipeline.tly",
            env=trusted)
        assert (output / "CLIUtilGen").is_file()
        reject("kernel-assert", imports + phases +
               'Host:Call(name: "yass.require_equal"){Bits:mulib_popcount_u64{255};'
               ' Host:Value{7};};', env=trusted, error="assertion failed")
        reject("kernel-disabled", imports + phases, error="TILLY_ALLOW_NATIVE_KERNELS")
    else:
        raise SystemExit("usage: check_host.py YASS [--kerncc]")
print("YASS KernCC integration checks passed" if len(sys.argv) > 2 else
      "YASS Extens1bl host checks passed")
