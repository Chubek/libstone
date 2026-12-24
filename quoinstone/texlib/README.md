# Bundled TeX data

QuoinTeX boots in extended Plain TeX mode using `etex.ini`, `etex.src`,
`plain.tex`, `hyphen.tex` and the Computer Modern and `manfnt` metrics
in this directory. It also contains `etexdefs.lib`, the local TeX
configuration, and Computer Modern Type 1 outlines and their map.
QuoinTeX builds the e-TeX executable from the repository's source snapshot.
The native PostScript component uses the same metrics and outlines to
convert DVI to PostScript or PDF.

- `--texlib DIR` or `QUOINTEX_TEXLIB=DIR` selects a different data directory.
  CMake installs the bootstrap data in `share/quoinstone/texlib` by default.
- `TEXINPUTS` adds macro and pattern search paths. `TFMFONTS` and `TEXFONTS`
  add metric search paths. These paths are searched before the bundled data.
  Document `\input` also searches the source directory. `T1FONTS` supplies
  additional outline directories. Use `TEXMFCNF` to select a different
  kpathsea configuration.
- `--tex-format NAME` or `QUOINTEX_FORMAT=NAME`, with `TEXFORMATS` set to the
  appropriate search path, loads an existing extended format instead of
  building it. The format must be compatible with the selected pdfTeX binary.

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

`plain.fmt` is a historical TeX82 artifact. QuoinTeX builds a fresh e-TeX
format or uses the configured pdfTeX format. `PlainTeX.tex` and
`Bootstrapped.sh` are historical bootstrap inputs.

Licenses remain those of the Knuth Computer Modern fonts, plain TeX, and the
TeX Live distribution. See the TeX Live documentation for redistribution terms.
