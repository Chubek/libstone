"""Exercise the QuoinTeX CLI with the real e-TeX runtime and format search."""
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile


tex = pathlib.Path(sys.argv[1]).resolve()
ps = pathlib.Path(sys.argv[2]).resolve()
pdftex = pathlib.Path(sys.argv[3]).resolve()
bundled = pathlib.Path(__file__).resolve().parents[2] / "texlib"


with tempfile.TemporaryDirectory(prefix="quointex-test-") as tmp:
    root = pathlib.Path(tmp)
    source_dir = root / "source files"
    source_dir.mkdir()
    (source_dir / "local.tex").write_text(r"\def\localvalue{40}")
    document = r"""
\input local
\unless\ifdefined\eTeXversion \errmessage{No e-TeX}\fi
\unless\ifcsname localvalue\endcsname \errmessage{Missing input}\fi
\ifnum\pdfshellescape=0 \else \errmessage{Shell escape is enabled}\fi
\countdef\highcount=32767
\highcount=\numexpr \localvalue+2\relax
\ifnum\highcount=42 \else \errmessage{Bad integer expression}\fi
\ifdim\dimexpr 1pt+2pt\relax=3pt \else \errmessage{Bad dimension expression}\fi
\protected\def\protectedmacro{bad}
\edef\saved{\protectedmacro\unexpanded{\hidden}}
\def\expected{\protectedmacro\hidden}
\ifx\saved\expected \else \errmessage{Bad protected expansion}\fi
e-TeX output \detokenize{with extra primitives}.
"""
    source = source_dir / "-example.tex"
    source.write_text(document)
    env = os.environ.copy()
    for name in ("QUOINTEX_TEXLIB", "QUOINTEX_FORMAT", "TEXINPUTS", "TEXFORMATS", "TEXFONTS", "TFMFONTS", "TEXMFCNF"):
        env.pop(name, None)
    env["PATH"] = str(root / "empty-path")

    def run(*args, check=True, **kwargs):
        return subprocess.run([tex, *map(str, args)], cwd=root,
                              env=kwargs.pop("env", env), check=check, capture_output=True,
                              timeout=30, **kwargs)

    result = run("--verbose", source)
    assert b", 1 paged-output pages" in result.stderr, result.stderr
    pdf = source.with_suffix(".pdf")
    assert pdf.read_bytes().startswith(b"%PDF-")
    dvi = run("-f", "dvi", "-o", "-", source).stdout
    assert dvi.startswith(b"\xf7\x02")
    assert subprocess.run([ps, "--dvi-pdf"], input=dvi, env=env, check=True,
                          capture_output=True, timeout=30).stdout.startswith(b"%PDF-")
    assert subprocess.run([ps, "--dvi-pdf"], input=dvi[:-4], env=env,
                          capture_output=True, timeout=30).returncode != 0
    assert run("-f", "ps", "-o", "-", source).stdout.startswith(b"%!PS-Adobe-")
    assert b"%%QuoinMath: 1" in run("--semantic", "-f", "ps", "-",
                                      input=b"$x^2$").stdout

    # A two-page job and a TeX error must both leave the previous result intact.
    original = pdf.read_bytes()
    source.write_text(document + "\n\\vfill\\eject Page two.\n")
    result = run("--max-pages", 1, source, check=False)
    assert result.returncode != 0 and b"page count exceeds limit" in result.stderr, result.stderr
    assert pdf.read_bytes() == original
    source.write_text(r"\undefinedprimitive")
    assert run(source, check=False).returncode != 0
    assert pdf.read_bytes() == original
    assert not list(source_dir.glob("*.log"))

    # A custom data directory affects the format built by QuoinTeX.
    custom = root / "custom texlib"
    shutil.copytree(bundled, custom, ignore=shutil.ignore_patterns("*.fmt"))
    (custom / "etex.ini").write_text("\\input etex.src\n\\def\\custommarker{29}\n\\dump\n")
    test = b"\\ifnum\\custommarker=29 OK\\else\\errmessage{Wrong format}\\fi\\bye\n"
    custom_env = {**env, "QUOINTEX_TEXLIB": str(custom)}
    assert run("-", input=test, env=custom_env).stdout.startswith(b"%PDF-")
    assert run("--texlib", custom, "-", input=test).stdout.startswith(b"%PDF-")

    # Macro and metric lookups can also be overridden independently.
    inputs = root / "extra"
    inputs.mkdir()
    (inputs / "extra.tex").write_text(r"\font\extra=metricprobe \extra")
    shutil.copyfile(bundled / "cmr10.tfm", inputs / "metricprobe.tfm")
    extra_env = {**env, "TEXINPUTS": "extra", "TEXFONTS": "extra"}
    assert run("-f", "dvi", "-", input=b"\\input extra\nTest\\bye\n",
               env=extra_env).stdout.startswith(b"\xf7\x02")

    # A prebuilt format is selected through TEXFORMATS, including relative entries.
    formats = root / "formats"
    formats.mkdir()
    bootstrap = subprocess.run(
        [pdftex, "-ini", "-etex", "-progname=etex", "-jobname=custom",
         "-no-shell-escape", "-interaction=nonstopmode", "-halt-on-error", "etex.ini"],
        cwd=formats, env={**env, "TEXMFCNF": str(bundled), "TEXINPUTS": str(custom), "TFMFONTS": str(custom)},
        input=b"", check=False, capture_output=True, timeout=30,
    )
    assert bootstrap.returncode == 0, bootstrap.stdout
    format_env = {**env, "TEXFORMATS": "formats", "QUOINTEX_TEXLIB": str(bundled)}
    assert run("--tex-format", "custom.fmt", "-", input=test, env=format_env).stdout.startswith(b"%PDF-")

    # A successful job with no shipouts does not create an empty output file.
    assert run("-", input=b"\\bye").stdout == b""
