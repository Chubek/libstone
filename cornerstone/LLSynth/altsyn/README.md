# SynthML front end

This directory contains the alternative concrete syntax for LLSynth:

* `SynthML.asdl` — typed AST schema with source locations.
* `synthml.g` — Aurocks scannerless grammar.
* `src/emit.cpp` — deterministic AST-to-`.llsynth` emitter.
* `src/main.cpp` — the `synthml` CLI.
* `tests/test_synthml.py` — translation, code-generation, and runtime tests.

Build it standalone:

```sh
cmake -S cornerstone/LLSynth/altsyn -B build/llsynth-alt \
  -DSYNTHML_AUROCKS=/path/to/aurocks \
  -DSYNTHML_ASDLC=/path/to/asdlc
cmake --build build/llsynth-alt --parallel
python3 cornerstone/LLSynth/altsyn/tests/test_synthml.py \
  --synthml build/llsynth-alt/synthml \
  --driver cornerstone/LLSynth/scripts/llsynth.pl
```

Inside a larger tree that defines `aurocks` (or `aurocks_compiler`) and
`ASDL::asdlc`, enable `-DLLSYNTH_BUILD_SYNTHML=ON` in
`cornerstone/LLSynth`, or add this directory with `add_subdirectory`.

See [the syntax and usage reference](../docs/altsyn.md).
