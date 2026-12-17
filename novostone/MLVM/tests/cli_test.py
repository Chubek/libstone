#!/usr/bin/env python3
import os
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


def test_xtl(cli, xtlsh, ildump, root):
    env = dict(os.environ, MLVM_XTLSH=str(xtlsh), MLVM_ILDUMP=str(ildump), TCLLIBPATH="")

    def xtl(*args, code=0, environment=env):
        return invoke([cli, "xtl", *args], cwd=root, env=environment, code=code)

    project = root / "example project"
    listing = root / "example.il"
    package = root / "package dir"
    xtl("init", f"{project}/", "Example::Math", "1.2")
    assert xtl("run", project).stdout == "42\n"
    main = project / "main.tcl"
    main.write_text('puts "$argc|[lindex $argv 0]|[lindex $argv 1]"\n')
    expected = "2|two words|[unexpanded];\n"
    assert xtl("run", project, "--", "two words", "[unexpanded];").stdout == expected

    xtl("build", project, "-o", listing)
    direct = invoke([ildump, main], cwd=root, env=env)
    assert listing.read_text() == direct.stdout and direct.stdout.strip()
    initial = listing.read_bytes()
    assert "refers to input" in xtl("build", project, "-o", main, code=1).stderr
    main.write_text("puts {unterminated\n")
    assert "compilation failed" in xtl("build", project, "-o", listing, code=1).stderr
    assert listing.read_bytes() == initial
    main.write_text("error {deliberate failure}\n")
    assert "deliberate failure" in xtl("run", project, code=1).stderr
    missing = dict(env, MLVM_ILDUMP=str(root / "absent-provider"))
    assert "cannot start Xtl tool" in xtl(
        "build", project, "-o", listing, code=1, environment=missing
    ).stderr

    script = project / "package.tcl"
    script.write_text('proc example_answer {} {return 42}\npackage provide Example::Math 1.2\n')
    xtl("package", project, "-o", f"{package}/")
    relocated = package.rename(root / "relocated package")
    dependency = root / "consumer.tcl"
    dependency.write_text(
        'lappend auto_path [lindex $argv 0]\n'
        'set ver [package require -exact Example::Math 1.2]\n'
        'puts "$ver [example_answer]"\n'
    )
    result = invoke([xtlsh, "--", dependency, relocated], cwd=root, env=env)
    assert result.stdout == "1.2 42\n"
    xtl("package", project, "-o", relocated, code=1)
    assert (relocated / "package.tcl").read_text() == script.read_text()

    empty = root / "empty project"
    empty.mkdir()
    xtl("init", empty, "Example", "1", code=1)
    assert list(empty.iterdir()) == []
    malformed = root / "malformed package"
    script.write_text("package provide {unterminated\n")
    xtl("package", project, "-o", malformed, code=1)
    assert not malformed.exists()
    assert "unsupported" in xtl("native", project, code=2).stderr
    assert not list(root.glob(".mlvm-*"))


def main():
    mode, cli, *tools = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="mlvm-cli-") as directory:
        root = Path(directory)
        if mode == "ccamr":
            test_ccamr(Path(cli).resolve(), root)
        elif mode == "xtl":
            test_xtl(Path(cli).resolve(), *(Path(tool).resolve() for tool in tools), root)
        else:
            raise ValueError(f"unknown test mode: {mode}")


if __name__ == "__main__":
    main()
