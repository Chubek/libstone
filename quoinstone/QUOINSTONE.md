# TeXScrape

This repository contains code extracted from TeX's original *tangled* literate programming PDF. This 'tangled' code is in `TeXSource/TeX.p`. We have also converted this Pascal-H code to YAML, a format we call "CodeYAML". We have then converted this CodeYAML into C, D and Go, in `Artifacts`.

I want you to rework `Artifacts/TeX.c` to *working code* in file `Working/TeX.c`. It should convert `Artifacts/TeX.c` into working code that compiles DVI from raw TeX code.
