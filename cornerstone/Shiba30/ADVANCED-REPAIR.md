# Optional advanced repair providers

Link the normal Shiba30 SDK and include `<shiba30/advanced_repair.hpp>`.
This optional C++20 header requires Firestone's SDK include root (the
directory containing librepair, libsynth and libproof) and vendored Boost
headers. No backend, native code execution, solver executable or
additional compiled Shiba30 library is required.

The extensions register through the same repair engine as other providers.
Keep the provider and validator objects alive for every generation that
uses them; their callback pointers are borrowed and their buffers are
copied synchronously by the repair engine.

* Construct `advanced_repair::scope` with the exact source snapshot,
  filename, diagnostic code, diagnostic byte span and source revision.
  It prevents the task from being reused for unrelated diagnostics or stale
  source. For each new translation construct a new scope.
* An `expression_provider` takes an independently supplied
  `firestone::repair::ExpressionTask` (typed variables, examples, grammar,
  and search limits). `install(engine)` registers a bounded provider.
  Firestone LibRepair constructs the finite expression alternatives;
  the actual LibSynth ProgramRepair selector chooses an accepted candidate
   by AST node cost within its explicit selection budget. A finite sample
   match is only a speculative proposal with MAYBE_INCORRECT applicability.
   The unchanged expression is excluded during enumeration, so it cannot
   prevent the search from considering a larger replacement. Enumeration and
   selection limits can still prevent an available alternative from being
   found; a candidate returned after a limit is not a global minimum.
  Checked signed i64 and Boolean expression semantics are not general C
  integer promotions, pointer or effect semantics. The host must constrain
  the grammar and typed scope appropriately; the ordinary Shiba30 reparse /
  semantic validator should still be used. No assertion of whole-program
  intent, correctness or global minimality follows from sample matches.
* `certificate_validator` registers an optional proof checker for the same
  source scope. Its trusted frontend `derive` callback must independently
  derive the formal obligation from the actual changed source and the
  user-supplied specification; it returns that judgment and the proposed
  certificate. LibProof replays the certificate against precisely that
  judgment, designated theory, axiom-free policy and bounded proof kernel.
  No open assumptions or axiom-dependent conclusions are accepted.
  Unmodeled source, invalid or unrelated certificates, missing proof,
  exceptions and resource limits are UNKNOWN, not validation or evidence
  of refutation. A checked judgment says only what the independently
  derived model establishes. The adapter does not prove that the lowering
  is faithful, prove the entirety of the C translation unit, or produce
  a proof automatically.

For a direct regression (from the checkout root):

```sh
c++ -std=c++20 -Wall -Wextra -Wpedantic \
    -I cornerstone/Shiba30/SDK/include -I cornerstone/Shiba30/include \
    -I firestone -isystem third_party/boost/include \
    cornerstone/Shiba30/tests/advanced_repair.cpp -o /tmp/shiba-advanced-repair
/tmp/shiba-advanced-repair
```

The test exercises the actual callback adapters, finite synthesis and
LibSynth selection, unchanged-expression exclusion, stale snapshots, callback
failures, exact certificate checking, rejected mismatched or open claims and
proof budgets. The regular repair-engine registration
and validation pipeline remain responsible for collecting evidence and
previewing candidates; the extensions do not write source files.
