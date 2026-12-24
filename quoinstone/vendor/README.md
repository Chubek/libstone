# Built-in e-TeX engine

`pdftex-77a4817.tar.xz` is the unmodified `source` tree from
[TeX-Live/pdftex, commit 77a4817](https://github.com/TeX-Live/pdftex/tree/77a4817da6a8d3cb1f43b5fac069411b26da03d4/source).
It includes the original license notices and Web2C build infrastructure.
The engine is GPL-2.0-or-later. The archive is the same snapshot previously
shipped by Quoinstone's TeX82PS project. The build compiles a private engine
helper and its libraries from this archive without downloading anything.

`fribidi-1.0.16.tar.xz` is the unmodified
[FriBidi 1.0.16 source release](https://github.com/fribidi/fribidi/releases/tag/v1.0.16).
The semantic renderer builds it statically for Unicode bidi resolution.
FriBidi is LGPL-2.1-or-later; its source archive includes the license.
HarfBuzz, utf8proc and the Type 1 portions of FreeType come from the
repository's `third_party` directories.
