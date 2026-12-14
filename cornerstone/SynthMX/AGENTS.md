# SynthMX agent handoff

The compiler and supported syntax live here under `cornerstone/SynthMX`.
Start with `make`, run the examples in README.md, and read
`docs/Language.md` and `docs/Implementation.md` before extending the dialect.
Use the C++20 Makefile and the existing independent headers in
`../../firestone/libsynth`. Keep tool-specific semantics in SynthMX.

## Remaining stages

1. **Frontend and diagnostics (complete).** Version 2 adds token spans,
   named fixtures, typed literals and structured syntax over the current AST.
   The unversioned syntax remains supported. Run `make test` for frontend
   diagnostics and interpreted/native parity.
2. **CLI interface and scenarios (complete).** Version 2 supports declared
   arguments, option aliases, and invocation fixtures with an in-memory
   filesystem and exact stdout, stderr, and exit status. `make test` checks
   executable parity for missing paths, invalid options, and filenames with
   unusual bytes.
3. **Components and effects (complete).** Registry effects are checked
   against declared capabilities. Metadata and traversal use an injected
   host or fixture filesystem. `make test` checks both runtime paths,
   including symlinks and filesystem errors.
4. **Sketches and composition.** Add named typed holes, helper definitions
   and a checked implementation IR. Synthesize visibility, ordering and
   formatting independently and check the composed CLI against full scenarios.
   Shared hole names must receive the same term at every occurrence.
5. **Contracts and verification.** Add a finite contract evaluator first.
   Connect LibSynth CEGIS to a deterministic fixture generator, then add a
   solver path for supported pure fragments. Keep proof scope and evidence in
   results. Preserve timeout, unsupported and inconclusive statuses through
   the driver.
6. **Backends and tooling.** Add an explicit native build command and stable
   IR output. Add C11 or Cephyr lowering after agreeing on runtime ownership
   and effects. Compare generated and interpreted bytes, errors and statuses
   before advertising a backend.
7. **Utility coverage.** Expand the shipped cat, wc and ls subsets in small
   steps. Add multi-path handling and long listing before recursion. Document
   each supported option and run deterministic fixtures and host parity
   checks before claiming broader conformance.

Finish each stage with a usable driver path, an example that distinguishes
the new implementation from plausible wrong candidates, and an update to the
language reference. Keep process I/O outside candidate evaluation. Report
finite examples as finite evidence and surface all budget cutoffs.
