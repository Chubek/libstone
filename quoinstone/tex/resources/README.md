# TeX resources

`knuth` contains regular, unmodified copies of `plain.tex`, `hyphen.tex`,
and the Computer Modern and `manfnt` TFM files from the repository's
[TeXLib](../../../.aux/decomissioned/quoinstone/TeXLib) collection. These
are the original Knuth assets distributed by TeX Live. The launcher
rebuilds its format from source; no binary format is shipped.
The [Knuth license](https://ctan.org/license/knuth) permits unmodified
redistribution; modified versions must be renamed.

`outlines/cm*.pfb` are unmodified Computer Modern Type 1 files from the
[AMSFonts distribution](https://ctan.org/pkg/amsfonts), obtained from
TeX Live's `fonts/type1/public/amsfonts/cm` tree. Only files corresponding
to the existing Computer Modern TFM set are bundled. They are copyright
the American Mathematical Society and distributed under the
[SIL Open Font License 1.1](outlines/AMS-OFL.txt).

`outlines/manfnt.pfb` is Taco Hoekwater's unmodified 1998 Type 1 version
of Donald Knuth's manual font from the CTAN
[manual](https://ctan.org/pkg/manual) package (`manfnt-font` in TeX Live).
It is copyright Taco Hoekwater and distributed under the
[Knuth license](https://ctan.org/license/knuth).

The Type 1 reader uses FreeType from [`third_party/freetype`](../../../third_party/freetype).
Portions of the TeX executable are copyright The FreeType Project;
see its [license](../../../third_party/freetype/LICENSE.TXT).
