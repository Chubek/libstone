# SyGuS 2.1 replay corpus

`sygus_queries.inc` records exact scripts from the historical LibSynth emitter
at `aa655af4d95f2f030c26f96b2a1190598891e6a8`. Current LibSynth supplies wire
helpers and does not synthesize these scripts itself. Normal CTest uses the
snapshot without Firestone source or an external solver. The five scripts
exercise mathematical addition (`LIA`), squaring (`NIA`), their checked BV65
encodings, and a checked comparison returning BV2. The regression also adds
a pair of opposite definedness checks at integer overflow to the packed
square problem.

To regenerate from the repository root:

```sh
scratch=$(mktemp -d)
git archive aa655af4d95f2f030c26f96b2a1190598891e6a8 firestone/libsynth |
  tar -x -C "$scratch"
g++ -std=c++20 -Wall -Wextra -Werror -I "$scratch/firestone/libsynth" \
  -I headstone/SMTLIB2/include headstone/SMTLIB2/tests/sygus_generate.cpp \
  -o "$scratch/generate"
"$scratch/generate" > "$scratch/sygus_queries.inc"
cmp "$scratch/sygus_queries.inc" headstone/SMTLIB2/tests/sygus_queries.inc
```

Snapshot SHA-256: `aaa4ea8a589c1b98c000585f26c08fac4e7169527d58f40a78f24d53e05b664e`.

The `smtlib2_sygus_tests` target checks exact result bodies to detect width
changes or out-of-grammar replacements. It also checks determinism,
exhaustive universal replay, true finite grammar exhaustion, depth/work/size
limits, an ill-sorted unreachable production, and refusal of unsupported
input. `smtlib2_installed_consumer` runs SyGuS through a relocated install
with an empty `PATH`; `firestone.synth.sygus` exercises the current wire
renderer and acceptance path with the in-process solver.

The default search permits derivation height 6, 4,096 stored terms, 200,000
structural enumeration/replay units, and 512 syntax nodes per candidate. The
separate reader bounds source bytes, tokens, and nesting. Integer replay is
exact up to 4,096-bit magnitudes and BV uses the existing 1–4,096-bit value
layer. For universally declared variables, the work budget must cover every
Boolean/BV valuation; by default their combined width is limited to 8 bits.
A truncated search does not establish infeasibility.
