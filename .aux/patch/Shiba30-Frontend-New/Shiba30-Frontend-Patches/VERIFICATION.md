# Verification report

Base: `48804db66e80ecd0348db6cbc50268113c03dad8`

- GCC/G++ 14.2.0, x86-64 Linux, CMake Debug standalone Shiba30 configuration.
- All **32/32 CTests passed** on the final combined source, including all 25
  pre-existing regression suites, native semantic providers/revision invalidation,
  structured diagnostics/catalog/attached fixes, repair generation/validation,
  Lua and Xtl bindings, the Firestone frontend bridge, C23 constraint/numerical
  regressions, and optional synthesis/proof validation.
- All 17 previously identified semantic false acceptances now reject under both
  Shiba30 and GCC's C2x pedantic frontend on this host. See `oracle-probes.txt`
  for the precise cases; these are targeted probes, not a population-wide
  conformance estimate.
- The initial default C23 transformation bypass regression now rejects an
  undeclared identifier injected in a transform. The provider test also checks
  invalidation after direct mutation, additive rules, independent stage
  replacement and restoration, incomplete status, and shared typedef/binding
  facts.
- The diagnostics regression exercises info, labels, suggestions, source-bound
  fixes, overlapping edit rejection, locale templates and policy; the native
  diagnostic fix provider generates separate immutable previews.
- Each original changed path was retrieved from the base Git tree by object ID
  and hashed. The eight patches were checked and applied in series to a clean
  reconstruction of all 43 changed paths (including new paths). The byte
  contents and mode of every resulting file match the source used for the build.
  The included apply.sh's collective check/apply also passed on that reconstruction.
- Full monorepo build, a complete C23 conformance suite, production
  language-server integration and non-x86 host testing were not performed.

## Boundaries

The default provider is C23-specific and extensible; it is not an exhaustive
ISO C23 conformance implementation. Bit-precise expression evaluation is
bounded to 4096 bits and the target model handles integer and pointer
widths, not arbitrary platform record/bit-field ABI layouts. The remaining
portable or target-dependent cases, unsupported complex expressions, complex
type/layout, and cross-unit constraints are described in FRONTEND-SERVICES.md.
The native C23 type checker combines binding and declaration/type checking;
the SDK allows overriding that service or individual control, constant/layout,
and flow services, as well as replacing the entire model. The frontend is
not a native code generator.

Repair previews are tied to the source and analysis revision. Include and
macro expansion provenance is conservative; unknown mapping is not silently
converted into a physical edit. The fresh built-in replay validator returns
Unknown for configurations it cannot faithfully reproduce. Optional
example-directed synthesis works on a bounded checked i64/Boolean model and
does not establish general C semantics. The proof adapter requires a
host-supplied independent obligation derived from the edited source and
checks the associated LibProof certificate; it does not automatically prove
whole-program behavioral correctness or programmer intent.

## Installed SDK verification

The final package was installed and moved to another prefix. A separate
CMake project using find_package(Shiba30 CONFIG REQUIRED) built and ran a
C11 consumer (native unresolved-name diagnostic → validated source repair
preview) and a C++20 consumer (typedef-based native semantic facts).
The relocated CLI --help ran successfully. All 9 installed C public
headers independently passed strict C11 syntax checks, and all 37 installed
C++ SDK headers independently passed C++20 syntax checks, including the
optional Firestone bridges with Firestone and Boost include directories.
