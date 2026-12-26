# Bundled TeX data

Quoinstone uses the TrueType fonts for native layout and the Computer Modern
metrics and Type 1 outlines for DVI conversion. CMake installs the data in
`share/quoinstone/texlib` by default.

- Native `\input` searches the source directory, `TEXINPUTS`, and the data
  directory selected by `--texlib DIR` or `QUOINTEX_TEXLIB`, then the bundled data.
- `--tex-format NAME` or `QUOINTEX_FORMAT=NAME` selects a native format,
  searched in the working directory and through `TEXFORMATS`.

They were copied from the operator's TeX Live tree:

- Environment variable: `TEXMF_MAIN`, falling back to `TEXMFMAIN` when the
  former is unset.
- Source in this installation: `/mnt/aleph/texlive/2024`.
- TeX Live version: 2024 (TeX82-compatible format).

Contents:

| File | Source | Purpose |
| --- | --- | --- |
| `etex.ini`, `etex.src` | TeX Live's e-TeX distribution | Extended Plain format initialization |
| `etexdefs.lib` | `texmf-dist/tex/plain/etex` | Symbolic names for e-TeX constants |
| `cmtt10.tfm` | `texmf-dist/fonts/tfm/public/cm/cmtt10.tfm` | Typewriter font used by generated reports |
| `plain.fmt` | `texmf-var/web2c/tex/tex.fmt` | Plain-TeX format; TeX82 looks for `plain.fmt` by default |
| `plain.tex` | `texmf-dist/tex/plain/base/plain.tex` | Plain-TeX source for format rebuilding |
| `hyphen.tex` | `texmf-dist/tex/generic/hyphen/hyphen.tex` | Plain-TeX hyphenation patterns |
| `cm*.tfm` | `texmf-dist/fonts/tfm/public/cm/` | Computer Modern metrics preloaded by plain TeX |
| `manfnt.tfm` | `texmf-dist/fonts/tfm/public/knuth-lib/manfnt.tfm` | Plain-TeX logo/symbol font metrics |
| `outlines/cm*.pfb`, `quointex.map` | TeX Live's AMSFonts distribution | Computer Modern Type 1 rendering; [SIL OFL 1.1](outlines/AMS-OFL.txt) |
| `outlines/manfnt.pfb` | CTAN `manfnt-font` | Taco Hoekwater's Type 1 version of the manual font; Knuth license |
| `semantic-fonts/Liberation*.ttf` | Liberation Fonts 2 | Default sans-serif and monospace fonts; [SIL OFL 1.1](semantic-fonts/Liberation-OFL.txt) |
| `semantic-fonts/Noto*.ttf` | Noto Fonts | Arabic, math and symbol fallback; [SIL OFL 1.1](semantic-fonts/Noto-OFL.txt) |

The original `plain.fmt`, `etex.ini`, `etex.src`, `etexdefs.lib`, `PlainTeX.tex`,
and `Bootstrapped.sh` are historical material. The native engine does not use
them to bootstrap, and `plain.fmt` is not a native Quoinstone format.

Licenses remain those of the Knuth Computer Modern fonts, plain TeX, and the
TeX Live distribution. See the TeX Live documentation for redistribution terms.
