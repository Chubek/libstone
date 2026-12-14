# Implementation and extension points

- `src/parser.cpp` tokenizes byte-oriented specifications, records source
  spans, and parses legacy declarations and version 2 blocks into the same
  model.
- `src/synthesis.cpp` resolves holes, checks types and permitted input
  operations, interns structural identities, and lowers rules into
  `grammar::Grammar`. It validates each root candidate against every fixture.
- `src/operations.cpp` registers signatures, typed effects, evaluators and
  C++ spellings.
- `include/synthmx/runtime.hpp` implements semantics shared by interpreted
  and generated programs. The declared CLI uses the same argument handling
  for host and simulated runs. Generated source requires this include directory.
- `src/main.cpp` implements the compiler driver. Diagnostics use stderr so
  emitted C++ can be redirected from stdout.

The search owns term identities for a single invocation. Each ID depends on
the operation and ordered child IDs, or the typed value of a literal. Keep
this identity structural when adding counterexamples. An identity based on
current examples can become invalid when a new case distinguishes two terms.

The prototype buffers stdin and output in memory. Effectful operations use
the platform supplied for the invocation. During candidate evaluation this
is the fixture snapshot, so checking filesystem effects does not read the
host filesystem. Interpreted host runs and generated C++ share the runtime
implementation, including path validation and error reporting.

Filesystem handles belong to the runtime; native directory iterators are
released by scope, and `Input` borrows the platform only during evaluation.
The host filesystem is live: path checks and reads do not form an atomic
snapshot, so the symlink policy is not an isolation boundary under concurrent
filesystem mutation. Fixture snapshots model sizes, kinds, listings, and
missing paths, but do not model permission failures or concurrent mutation.

See [AGENTS.md](../AGENTS.md) for implementation order and completion criteria.
