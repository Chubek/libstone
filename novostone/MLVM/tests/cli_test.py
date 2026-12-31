#!/usr/bin/env python3
from pathlib import Path
import subprocess
import sys
import tempfile


def invoke(command, *, cwd, env=None, code=0):
    result = subprocess.run(command, cwd=cwd, env=env, text=True, capture_output=True, timeout=30)
    if result.returncode != code:
        raise AssertionError(
            f"{command!r}: expected exit {code}, got {result.returncode}\n"
            f"stdout: {result.stdout}\nstderr: {result.stderr}"
        )
    return result


def test_ccamr(cli, root):
    source = root / "example.lua"
    artifact = root / "example.ccir"

    def mlvm(*args, code=0):
        return invoke([cli, *args], cwd=root, code=code)

    assert "Native code emission" in mlvm("--help").stdout
    source.write_text("local function add(a, b) return a + b end\nreturn add(19, 23)\n")
    mlvm("compile", source, "-o", artifact)
    original = artifact.read_bytes()
    assert original.startswith(b"CCIR")
    assert mlvm("verify", artifact).stdout == "verified: ccamr.semantic\n"
    source.unlink()
    assert mlvm("run", artifact).stdout == "42\n"

    source.write_text("local function\n")
    assert "parse failed" in mlvm("compile", source, "-o", artifact, code=1).stderr
    assert artifact.read_bytes() == original
    corrupt = root / "corrupt.ccir"
    corrupt.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
    assert "invalid-serialized-ir" in mlvm("verify", corrupt, code=1).stderr
    assert "deserialize failed" in mlvm("run", corrupt, code=1).stderr
    assert "unsupported" in mlvm("compile", source, "--native", code=2).stderr

    source.write_text("return 'a\\0b'\n")
    link = root / "existing link.ccir"
    link.symlink_to(artifact)
    assert "not a regular file" in mlvm("compile", source, "-o", link, code=1).stderr
    assert link.is_symlink() and artifact.read_bytes() == original
    mlvm("compile", source, "-o", artifact)
    assert mlvm("run", artifact).stdout == "a\0b\n"


def test_scripting(cli, root):
    def script(*args, code=0):
        return invoke([cli, "script", *args], cwd=root, code=code)

    scripts = {
        "ccamr": ('return extens1bl("mlvm.check_ccamr", "return 6 * 7")', "true\n"),
        "lazuli": ('extens1bl("mlvm.check_ccamr", "return 6 * 7")', "true\n"),
        "xtl": ('extens1bl mlvm.check_ccamr {return 6 * 7}', "1\n"),
    }
    languages = set(script("--languages").stdout.splitlines())
    assert languages <= scripts.keys()
    path = root / "host check"
    for engine, (source, expected) in scripts.items():
        path.write_text(source)
        if engine in languages:
            assert script(engine, path).stdout == expected
            path.write_text(source.replace("return 6 * 7", "local function"))
            assert str(path) in script(engine, path, code=1).stderr
        else:
            assert "backend unavailable" in script(engine, path, code=1).stderr
    assert "unknown Extens1bl language" in script("unknown", path, code=1).stderr


def main():
    mode, cli = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="mlvm-cli-") as directory:
        root = Path(directory)
        if mode == "ccamr":
            test_ccamr(Path(cli).resolve(), root)
        elif mode == "script":
            test_scripting(Path(cli).resolve(), root)
        else:
            raise ValueError(f"unknown test mode: {mode}")


if __name__ == "__main__":
    main()
