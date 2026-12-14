# Implementation and extension points

- `src/parser.cpp` tokenizes byte-oriented specifications, records source
  spans, and parses legacy declarations and version 2 blocks into the same
  model.
- `src/synthesis.cpp` resolves holes, checks types and permitted input
  operations, interns structural identities, and lowers rules into
  `grammar::Grammar`. It validates each root candidate against every fixture.
- `src/operations.cpp` registers signatures, host evaluators and C++ spellings.
- `include/synthmx/runtime.hpp` implements semantics shared by interpreted
  and generated programs. Generated source requires this include directory.
- `src/main.cpp` implements the compiler driver. Diagnostics use stderr so
  emitted C++ can be redirected from stdout.

The search owns term identities for a single invocation. Each ID depends on
the operation and ordered child IDs, or the typed value of a literal. Keep
this identity structural when adding counterexamples. An identity based on
current examples can become invalid when a new case distinguishes two terms.

The prototype buffers stdin and stdout in memory. Directory traversal reads
a single directory and does not query metadata. Fixture validation covers
stdout on successful inputs. There is no model of filesystem failures,
locale, terminal behavior, or filesystem mutation. The generated program
uses the same operations through normal C++ calls.

See [AGENTS.md](../AGENTS.md) for implementation order and completion criteria.
