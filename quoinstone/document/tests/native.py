"""Native QuoinTeX input lookup, rendering, and format selection."""
import os
import pathlib
import subprocess
import sys
import tempfile

tex, ps = (pathlib.Path(name).resolve() for name in sys.argv[1:])

with tempfile.TemporaryDirectory(prefix="quointex-test-") as tmp:
    root = pathlib.Path(tmp)
    env = {**os.environ, "PATH": str(root / "empty-path")}
    for name in ("QUOINTEX_TEXLIB", "QUOINTEX_FORMAT", "TEXINPUTS", "TEXFORMATS"):
        env.pop(name, None)

    def run(*args, source=b"", check=True, **kwargs):
        return subprocess.run([tex, *map(str, args)], input=source, cwd=root,
                              env=kwargs.pop("env", env), check=check,
                              capture_output=True, timeout=30, **kwargs)

    source_dir = root / "source files"
    source_dir.mkdir()
    (source_dir / "local.tex").write_text(r"\input{nested.tex}")
    (source_dir / "nested.tex").write_text(r"\def\localvalue{40}\qdef{value}{(from input)}")
    source = source_dir / "-example.tex"
    document = r"""
\input local
\count32767=\localvalue
\advance\count32767 by 2
\ifnum\count32767=42 \else\errmessage{Bad count}\fi
\ifnum\numexpr(10+4)*3\relax=42 \else\errmessage{Bad expression}\fi
Native output \qeval{\qvar{value}}.
"""
    source.write_text(document)
    result = run("--verbose", source)
    assert b", 1 paged-output pages" in result.stderr, result.stderr
    pdf = source.with_suffix(".pdf")
    original = pdf.read_bytes()
    assert original.startswith(b"%PDF-")
    dvi = run("-f", "dvi", "-o", "-", source).stdout
    assert dvi.startswith(b"\xf7\x02")
    assert subprocess.run([ps, "--dvi-pdf"], input=dvi, env=env, check=True,
                          capture_output=True, timeout=30).stdout.startswith(b"%PDF-")
    assert subprocess.run([ps, "--dvi-pdf"], input=dvi[:-4], env=env,
                          capture_output=True, timeout=30).returncode
    assert run("-f", "ps", "-o", "-", source).stdout.startswith(b"%!PS-Adobe-")
    assert b"%%QuoinMath: 1" in run("-f", "ps", "-", source=b"$x^2$").stdout

    source.write_text(document + "\n\\vfill\\eject Page two.\n")
    result = run("--max-pages", 1, source, check=False)
    assert result.returncode and b"page limit" in result.stderr, result.stderr
    source.write_text(r"\undefinedprimitive")
    assert run(source, check=False).returncode
    assert pdf.read_bytes() == original
    assert not list(source_dir.glob("*.log"))

    extra = root / "extra"
    extra.mkdir()
    (extra / "marker.tex").write_text(r"\def\marker{custom data}")
    for options, settings in [(("--texlib", extra), env), ((), {**env, "TEXINPUTS": "extra"}),
                              ((), {**env, "QUOINTEX_TEXLIB": str(extra)})]:
        assert b"custom data" in run(*options, "-f", "text", "-", env=settings,
                                     source=b"\\input marker\n\\marker").stdout

    formats = root / "formats"
    formats.mkdir()
    run("-f", "fmt", "-o", formats / "custom.fmt", "-",
        source=br"\def\macro#1/#2!{#2 and #1}\count27=29\dump\bad")
    document = br"\ifnum\count27=29 \macro first/second!\else\errmessage{Wrong format}\fi"
    settings = {**env, "TEXFORMATS": "formats", "QUOINTEX_FORMAT": "custom"}
    assert b"second and first" in run("-f", "text", "-", env=settings, source=document).stdout
    assert b"second and first" in run("--tex-format", formats / "custom", "-f", "text", "-",
                                      source=document).stdout
    assert run("-", source=br"\bye").stdout == b""
