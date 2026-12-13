# SynthMX agent handoff

The compiler and supported syntax live here under `cornerstone/SynthMX`.
Start with `make`, run the examples in README.md, and read
`docs/Language.md` and `docs/Implementation.md` before extending the dialect.
Use the C++20 Makefile and the existing independent headers in
`../../firestone/libsynth`. Keep tool-specific semantics in SynthMX.

## Remaining stages

1. **Frontend and diagnostics.** Add token spans, named fixtures, typed
   literals and a structured syntax over the current AST. Preserve existing
   files or introduce a versioned syntax. Cover duplicate declarations,
   mismatched operand types, malformed strings and recursive grammars.
2. **CLI interface and scenarios.** Replace the fixed input modes with declared
   arguments and options. Add in-memory filesystem fixtures and a result type
   with stdout, stderr and exit status. Add executable parity checks for
   missing paths, invalid options and filenames with unusual bytes.
3. **Components and effects.** Give registry entries typed effects and a
   capability check. Inject platform operations into the interpreter. Add
   file metadata and traversal as explicit operations, with fixture counterparts
   and rules for symlinks, errors and resource ownership.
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
