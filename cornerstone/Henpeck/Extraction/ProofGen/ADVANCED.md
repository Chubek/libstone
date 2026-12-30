# Positive nested folds, accessibility and checked native memory

This update is based on the `master` implementation (rather than a separate
follow-up branch). The old pure HPIR1 operations retain their numbers. New
HIS1 field tag 2 and the appended HPIR1 `GroupFold` opcode require this version
of the reader. Old readers reject the new constructs; previously specialized
constructive or declarative-target artifacts may need regeneration because
replay deliberately checks the exact lowering and target vocabulary.

## Nested strictly positive data

`inductive::Field::positive(type)` admits products and positive dependent
function codomains of arbitrary bounded nesting depth. Direct and mutually
recursive families may be used inside those shapes. A regular nested container
such as `Rose = Node(Forest)` and `Forest = Empty | More(Rose × Forest)` is an
ordinary mutual family block. Domains must be FSD1 types, with free references
restricted to previous Nat slots; negative recursive family occurrences fail
admission. Family indices continue to have the Nat index grammar.

```
family T(0);
constructor Leaf(n:Nat):T();
constructor Fan(children:pi(i:Nat,sigma(a:T(),T()))):T();
```

The `Fan` branch receives the original child-producing function and two
pointwise induction hypotheses. Each projection path through a product is
traversed left to right. Every positive function binder creates a lambda of
the same domain in the corresponding induction hypothesis. The source
kernel derives these hypotheses and their iota reduction; it does not accept
an unchecked fold or user-supplied path. See `Inductives/Inductive.hpp`.

HPIR1 has a grouped fold with one exhaustive, typed method group per selected
family. Each group can return a different type and capture surrounding
variables. The IR checker derives the induction argument types/paths from the
constructor declarations. The reference evaluator, Python, C++ and functional
emitters implement the same path rules; the prefix target parses the full IR.
The restricted C/Rust scalar and BV64 backends reject such computations.
Externally supplied raw closure values remain outside the reference evaluator
ABI. In particular, raw runtime inputs are not proofs of erased source indices.

This supports regular mutual containers, dependent products and positive
function fields (W-type-style branching). It does not add universe-polymorphic
or non-regular parameter-changing inductives such as unrestricted `Bush<A>`.

## Accessibility-based well-founded recursion

`Inductives/WellFounded.hpp` introduces a source-level recursor for **any
closed FSD1-definable relation on Nat-coded states**, independent of how
well-foundedness is proved. `R(m,n)` means that `m` precedes `n`. It does not
require the relation to be the natural order, or a particular syntactic
ranking function. The exact signature contains:

```
Acc(n)   <- n, (m : Nat) -> R(m,n) -> Acc(m)
```

The generated step receives a predecessor function of type
`(m : Nat) -> R(m,n) -> P(m)`. Therefore a recursive call is possible only
through checked predecessor evidence and the induction hypothesis of the
accessibility witness. `recursor(P, step)` takes an `Acc(n)` witness;
`define(P, step, wf)` additionally requires the kernel-checked theorem
`(n : Nat) -> Acc(n)` and returns a checked closed function. Neither the
relation nor `wf` is inferred from sample execution or solver status.

```cpp
#include "Inductives/WellFounded.hpp"
#include "Extraction/ProofGen/Constructive.hpp"
// relation : Nat -> Nat -> Type0; P : Nat -> Type_u
// step : (n : Nat) -> ((m : Nat) -> R(m,n) -> P(m)) -> P(n)
Henpeck::inductive::WellFounded wf(relation);
auto open = wf.recursor(P, step);
auto checked = wf.define(P, step, global_accessibility_proof);
auto bytes = Henpeck::inductive::serialize(checked);
// Pin wf.signature() when admitting or extracting this evidence.
```

See `Tests/proofgen/advanced.cpp` for a complete predecessor relation, a
constructive accessibility proof by NatRec and based J, and a genuinely
recursive step. The suite also checks open-recursion extraction, certificate
replay, closed application extraction, and rejects a counterfeit global
accessibility witness. The open recursor extracts when its motive has a
uniform runtime representation. A neutral computational J in an arbitrary
accessibility proof may still require closed specialization. Arbitrary
non-Nat-indexed carriers, nonuniform erasure and automatic synthesis of all
well-foundedness proofs remain outside this profile.

## Native memory effect certificates

`Targets/NativeMemory.hpp` adds a separate ordered effect IR (`HPMEM1`).
It deliberately does not admit memory effects through the pure HPIR rewrite
rules, whose equivalence theorem does not account for reads or writes.

```cpp
#include "Extraction/ProofGen/Targets/NativeMemory.hpp"
namespace mem = Henpeck::proofgen::native_memory;
using O = mem::Op;
mem::Program p{16, {
    {O::Load, 0, 0, 3},     // r0 = cells[3]
    {O::Load, 1, 0, 12},    // r1 = cells[12]
    {O::Add, 0, 1},
    {O::Store, 0, 0, 3},    // cells[3] = r0
    {O::Load, 2, 0, 3},     // read after write (aliases)
    {O::Store, 0, 2, 9}
}, 2};                     // return r2
// Persist mem::serialize(p) as memory.hpmem if using the CLI.
auto native = mem::emit(p);
bool ok = mem::replay(p, native);
```

```
henpeck-proofgen memory-native memory.hpmem --out memory-out
henpeck-proofgen memory-replay memory.hpmem memory-out
```

The ABI is `uint64_t entry(uint64_t *cells)` under System V AMD64. The caller
owns a valid aligned, readable/writable region of the declared length,
exclusive during execution, disjoint from code and the return stack. The
region length is bounded by the resource limits and the encodable displacement,
not by a hard-coded two-cell shape. Loads and stores are aligned word accesses
at static cell offsets. Four initialized-before-use virtual word registers map
to volatile CPU registers. The instruction subset includes constants, moves,
loads/stores, arithmetic/bitwise operations and literal shifts. The base pointer
is immutable.

Replay independently decodes actual machine bytes, rejects other register and
address modes, symbolic or negative/out-of-region offsets, uninitialized
registers, invalid shifts, and executable trailing bytes. It reconstructs
universal BV64 terms for the return value, **every** final cell (including
untouched cells), and every ordered read/write trace value. Addresses and access
kinds must also agree exactly. Exact unconditional HOL equalities are checked
by LibProof. `HPMN1` binds the expected source, actual machine bytes and each
proof. This is native effect preservation inside the stated memory/ABI model;
it is not a proof of arbitrary pointers, variable addresses, dynamic allocation,
concurrency, volatile MMIO, exceptions, calls, loops or general native programs.

## Python BV64

`python-bv64` is now a standard checked-source target. Its independent parser
requires a known ABI, the precise masking helper and a masked expression
around every operation. It decodes the text to a BV64 HOL term, then checks
exact unconditional equality to the source lowering. This differs from
ordinary `python`, which provides canonical-source replay. The `HPPY1`
evidence is independently replayed and trailing or altered source is rejected.

## Regression commands

The new CMake tests are `henpeck.proofgen.advanced` and
`henpeck.proofgen.advanced_exec`. In an environment without CMake:

```sh
cd cornerstone/Henpeck
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I. -I../../firestone -I../../headstone/SMTLIB2/include \
  Tests/proofgen/advanced.cpp -o /tmp/proofgen-advanced
c++ -std=c++17 -I. -I../../firestone -I../../headstone/SMTLIB2/include \
  CLI/ProofGen.cpp CLI/ProofGenMain.cpp -ldl -pthread -o /tmp/henpeck-proofgen
python3 Tests/proofgen/advanced_exec.py /tmp/proofgen-advanced c++ \
  "$PWD/../../firestone" /tmp/henpeck-proofgen
```

Tests exercise positive kernel reduction and extraction, nested mutual data,
proof-pinned recursion, target tampering, plus real executable native bytes on
Unix AMD64, checking both returned values, full memory, and guard cells.
Generated Python and C++ fold implementations are executed independently;
Python BV64 is exercised on edge cases and 4096 pseudorandom input pairs.

Validation of this update (Linux x86-64, GCC C++17 with strict warnings):

- 392 advanced checks, including 256 executions of emitted native machine code.
- 128 independent executions each of generated Python and C++ positive folds;
  4100 checked Python BV64 executions and memory CLI publication/tamper replay.
- All twelve existing ProofGen C++ test suites passed, including 5622 verified
  compilation checks and 534 constructive checks.
- 148 inductive kernel checks, 50 induction checks and the dependent frontend
  suite passed. CMake and the OCaml/SML/Scheme/Haskell toolchains were not
  available in this environment. Their new group-fold source artifacts were
  generated and replayed, but not independently executed here.
