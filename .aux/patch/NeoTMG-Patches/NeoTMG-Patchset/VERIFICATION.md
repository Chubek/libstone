# Verification report

## Base and replay

- Repository: Chubek/libstone
- Base: 2f70db72d2be79a596a19e160971cb453784e6e6
- Seven patches / 52 changed files / 4,863 insertions / 275 deletions.
- `git diff --check BASE..HEAD` succeeded.
- Clean base source snapshots were reconstructed from exact Git blobs and
  modes, not the modified working tree. Both the included `apply.sh`
  (preflight check plus application) and sequential `git am` succeeded.
- All 52 changed files in each replay compared byte-for-byte and by
  executable permission bits with the tested final source.

## Final build/run

All seven optional bridge build targets were rebuilt through `make check`.
This used Linux x86-64, GCC 14.2, Perl 5.40.1, the CCAMR and MuLL engines
from Libstone, Lua via texlua, Tcl-compatible examples via tclsh, and
protoc 28.3. The actual Xtl interpreter was not exercised; tclsh is the
documented portable adapter fallback.

| Configuration | Suites | Assertions | Result |
|---|---:|---:|---|
| Entire suite, ordinary native backend and all adapters | 17 | 564 | PASS |
| Additional Firestone native profile, including MLVM end-to-end | 3 | 138 | PASS |

No skipped suites or assertions in either final run. The profile rerun
includes overlapping assertions; the two figures are not a count of
unique independent test cases. The full log is included (temporary
checkout/protoc executable paths abbreviated).

Test highlights:

- Historical TMG core, standalone Perl export, grammar linker,
  IR/reference differential tests, invalid labels/arity/recursion,
  source diagnostics, explicit scanning/output limits.
- Firestone diagnostic rendering and exact-token, arity-aware repair
  suggestions without source mutation.
- Native XS ABI v1/v2, all eight v2 roles, process timeout and binary
  transport; actual MuLL, CCAMR and Lua/Tcl structured actions.
- IDL target validation, checked natural-number wire boundary,
  field-number stability and incompatible model changes; independent
  protobuf descriptor verifies the corrected named-message reference.
- Native SSA with CFG, loops, parallel copies, SysV parameters,
  deterministic differential integer tests and observable divide traps.
- Actual MLVM registry plus Tria parser, custom dialect authoring,
  alias signature/effect checks, cycle detection, integer and finite
  f64/bool execution, typed artifact provenance, independent verification
  of custom transforms, and linked native executables for both the
  integer SSA export and MLVM's MuLL assembly pipeline.
- The previous MuLL Open3 error is no longer reproduced.

This is subsystem-level verification; the Libstone monorepo build and
remote GitHub Actions run were not performed. No push was made.
