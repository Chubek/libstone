# ArchIRGen standard library and CCLog bridge

`std.ArchIRGen` connects LLSynth to the canonical ArchBE IR generators
through ArchML's compatibility API. A generator-time block exposes real
generated artifacts as typed, zero-argument LLSynth String functions.

```llsynth
.import std.ArchIRGen as IR
.archirgen typed-tac
.artifact header "IR.h"
.artifact implementation "IR.c"
.end
.rule Start
'syntax: EOF
'semantics: return header();
.end
```

A profile can be selected with `.archirgen target-ir from "profile.arch"`;
the path is relative to the specification. An optional trailing
`pipeline` enables IRGen's existing stages. Artifact names must exist in the
selected representation. The provider tracks the generator and transitive
architecture sources as dependencies, checking their SHA-256 digests.
It uses Python 3 (override with `LLSYNTH_PYTHON`) from a Libstone checkout;
it does not execute generated C or invoke a shell.

## Henpeck CCLog

CCLog's generated bundle includes `frontend.llsynth` and `lowering.json`.
The former uses `std.ArchIRGen:constructorTokens` to construct a flat token
vector from sorted constructor syntax. The latter preserves the checked
language's scalar term types, including otherwise ambiguous numeric literals.
The original proof evidence and semantics manifest retain their format.

From the Libstone root, with the CCLog bundle in `bundle/`:

```sh
perl cornerstone/LLSynth/scripts/llsynth.pl --mode=interpret -T python3 \
    -o frontend.py bundle/frontend.llsynth
printf '%s\n' 'Eq(Add(Lit(12),Lit(34)),Lit(46))' |
    python3 frontend.py --interpret |
    archstone/ArchBE/tools/archbe-llsynth lower-cclog \
      --model bundle/lowering.json -o generated
cc -std=c99 generated/IR.c generated/BuildProgram.c -o emit
./emit > Program.i
```

Constructor names depend on the language being generated. The adapter consumes
closed expressions only: Int (signed 64-bit), Nat (unsigned 64-bit), Bool,
arithmetic, comparison and Boolean operations. It rejects out-of-range
intermediates, invalid sorts, trailing inputs and unsupported denotations.
The generated C builder uses the real typed TAC API and verifier. It also
emits a result/assurance summary in `CCLogLowering.json`. This is not a
proof of HOL-to-machine correspondence, a native-code compiler, or a full
unbounded-integer runtime.

Python embedders can dispatch `generate_llsynth_artifacts`,
`lower_cclog`, and `read_cclog_tokens` via `archbe.irgen.api`.
Run the integration tests with
`python3 cornerstone/LLSynth/tests/stdlib/test_archirgen.py` from the checkout.
