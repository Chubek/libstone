# Bundled e-TeX compiler and LaTeX runtime

- `pdftex-77a4817.tar.xz` is the `source` tree from [TeX-Live/pdftex,
  commit 77a4817](https://github.com/TeX-Live/pdftex/tree/77a4817da6a8d3cb1f43b5fac069411b26da03d4/source),
  without changes. It includes upstream license notices and the Web2C build
  infrastructure. `make latex-compiler` builds this engine and its
  dependencies from source. The upstream engine is GPL-2.0-or-later.
- `latex-texlive-2025.tar.xz` contains the unmodified runtime and available
  `.source` packages from the [TeX Live 2025 final
  archive](https://ftp.math.utah.edu/pub/tex/historic/systems/texlive/2025/tlnet-final/archive/):
  `amsfonts`, `amsmath`, `atbegshi`, `atveryend`, `firstaid`, `fontname`,
  `graphics`, `graphics-def`, `hyphen-base`, `knuth-lib`, `l3backend`,
  `l3kernel`, `latex`, `latex-fonts`, `pdftex`, `tex-ini-files` and
  `unicode-data`. The `texmf-dist/tex` entries from the pdfTeX runtime
  package are merged into `tex`. Source and package metadata are preserved
  under `source` and `tlpkg`. The individual files carry their own license
  notices; see also the [AMS font license](../resources/outlines/AMS-OFL.txt).

No compiler executable or machine-specific format is in either archive.
The build produces both locally. The launcher uses its own `texmf.cnf` and
turns off shell escape and automatic external font or format generation.
