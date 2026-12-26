#!/usr/bin/env python3
"""Standalone generator checks, optionally followed by a QuoinLaTeX smoke test."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
lua = shutil.which("lua")
if not lua:
    raise SystemExit("lua is required")
binary = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    for path in HERE.iterdir():
        if path.is_file():
            shutil.copy(path, root / path.name)

    def generate(*args):
        return subprocess.run([lua, "chessvizz.lua", *args], cwd=root,
                              capture_output=True, text=True)

    result = generate("position.chess")
    assert result.returncode == 0, result.stderr
    assert r"\chessgraphic{184bp}{184bp}{" in result.stdout
    assert result.stdout.count(" 20 20; fill ") == 64
    assert "text 78 158 10 1 1 1 {Q}" in result.stdout
    assert "text 78 18 10 0 0 0 {Q}" in result.stdout
    graphical = result.stdout
    result = generate("--text", "position.chess")
    assert result.returncode == 0, result.stderr
    assert r"\chessrow{8 . . . q k . . .}" in result.stdout
    assert r"\chessrow{1 . . . Q K . . .}" in result.stdout
    (root / "position.tex").write_text(result.stdout)
    (root / "bad.chess").write_text("a1 K\na1 q\n")
    result = generate("bad.chess")
    assert result.returncode != 0 and "duplicate square" in result.stderr
    (root / "bad.chess").write_text("i9 K\n")
    result = generate("bad.chess")
    assert result.returncode != 0 and "invalid position" in result.stderr
    if binary:
        result = subprocess.run([str(binary), "--trusted-scripts", "-f", "text",
                                 "-o", "-", "demo.tex"], cwd=root,
                                capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        for expected in ("Field note", "Reviewed", "Chess position"):
            assert expected in result.stdout, result.stdout
        (root / "position.tex").write_text(graphical)
        for output_format, signature in (("pdf", b"%PDF-"), ("ps", b"%!PS-Adobe")):
            output = root / f"demo.{output_format}"
            result = subprocess.run([str(binary), "--trusted-scripts", "-f",
                                     output_format, "-o", str(output), "demo.tex"],
                                    cwd=root, capture_output=True)
            assert result.returncode == 0, result.stderr.decode()
            assert output.read_bytes().startswith(signature)
            if gs := shutil.which("gs"):
                subprocess.run([gs, "-q", "-dBATCH", "-dNOPAUSE",
                                "-sDEVICE=nullpage", str(output)], check=True)
        print("QuoinLaTeX smoke test passed")
    print("Chess generator tests passed")
