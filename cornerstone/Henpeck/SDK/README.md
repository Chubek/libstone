# Henpeck public extension SDK (v1)

The extension registry accepts native C or C++ proof producers, tactic
strategies, and presentation filters. CCAMR and Xtl adapters implement exactly
the same candidate contract. It requires the existing Firestone LibProof
kernel; no extension can create its own theorem handle. Source-tree consumers
use `<SDK/Plugin.hpp>` with the Henpeck source directory and Firestone include
directory, or CMake target `Henpeck::extension_sdk`.

```cpp
#include <SDK/Plugin.hpp>
using namespace Henpeck::sdk;
Registry registry;
registry.add("my.auto", HENPECK_PLUGIN_PROVER,
    [](const Request& request) { return tactic_candidate(request, "auto"); });
fp::Theory theory;
auto p = fp::Term::free("p", fp::Type::boolean());
fp::Judgment goal{{}, fp::implies(p, p)};
auto reply = registry.prove("my.auto", theory, goal);
if (reply) {
    // reply.certificate can be serialized and independently replayed;
    // reply.check.theorem is immutable, admitted by LibProof alone.
}
```

A proof producer returns an optional `FSP1;` certificate byte string. Nullopt
means no candidate (`Unknown`), not a refutation. Host validation checks the
input theory and judgment before dispatch. The returned artifact must decode
within the caller's limits, name the exact theory snapshot and prove exactly
the requested judgment including assumptions. The host checks it through
`Kernel::check` with the original policy, including classical rules and the
axiom allowlist. Malformed, forged, wrong-goal or wrong-theory candidates are
rejected, and a checked axiom-dependent theorem remains marked accordingly.
The SDK does not weaken the kernel's foundation or elevate arbitrary solver
verdicts. `tactic_candidate` provides `auto`, `finite`, `bv_decide`, `linarith`.
Custom producers may generate their own LibProof certificates.

Use `henpeck::bind_extension` from `<SDK/Embedding.hpp>` to bind a registered
prover to a source tactic alias in a `Session`. The alias must be a source
identifier that does not collide with existing tactics or proof commands.
The binding keeps the registry alive and resolves the provider by name when
invoked. An unavailable or rejected provider produces a source diagnostic;
no candidate is reported as an unsolved goal. The assembled theorem is
checked again before the workspace commits the source module.

A filter receives only a checked theorem's immutable judgment, exact theory
identity, dependencies and the initial presentation bytes. Its output is
arbitrary display text, not a certificate and not an authority on what was
proved. `Registry::filter` returns the **same checked theorem** associated
with the new presentation. Filtering does not rewrite, repair, discharge or
add logical evidence. Downstream rendering should label transformed text as
presentation, and use the theorem itself for canonical statements or claims
of validity. Renderers must escape data appropriate to the output format.

## Native C extension ABI

`HenpeckPlugin.h` is a standalone C11 header. `henpeck_plugin_v1` describes ABI
version, structure size, roles, unique symbol name, user context and an invoke
callback. `Registry::add_native` registers it without linking extension code
against C++ types. The optional `SDK/NativeLoader.hpp` uses POSIX `dlopen` and
an explicit path to locate `henpeck_get_plugin_v1`; the loaded module stays
mapped while an entry or running callback owns it. A native plugin returning
`HENPECK_PLUGIN_OK` must call the supplied `emit` exactly once; output is copied
immediately within the configured maximum. `HENPECK_PLUGIN_NO_RESULT` means
no emit, and all other returns mean error. Duplicate emission, missing result,
oversized result or malformed certificate fails. No exceptions may cross a
native C callback's language boundary. Inputs and callbacks are borrowed only
for the duration of invoke. Context ownership remains with the registering
caller/module and must outlive invocation. The C structure is an in-process
native ABI, not a cross-architecture serialization of pointers and `size_t`.

`theory` is a canonical Firestone theory bytestring. `goal` has magic `HPG1;`
followed by the canonical judgment encoding described in Firestone's proof
manual. The module-specific policy/dependency records use `HPA1;` followed by
canonical decimal count/semicolon and sorted, decimal-length-prefixed names.
`display` is human-readable only; `presentation` is filter input. Byte ranges
may contain NUL; sizes are authoritative. `dependencies` is nonempty only as a
filter-side encoded theorem dependency set; `axiom_policy` is a prover-side
allowlist and empty-set record for filters. Prover requests carry the full
limits record's scalar values, and filters cannot invoke the proof tactics.

A runnable C11 module (`../Extensions/tests/native_plugin.c`) echoes a filter
presentation. The test binary loads it with `load_native`, verifies binary
bytes including NUL and confirms the theorem remains unchanged.

## Trust, resources and concurrency

Native callbacks are **trusted executable code**; the ABI is not a security
sandbox. A callback can crash, block, mutate process state or tamper with the
checker. Do not load unknown code into a trusted process. Scripts require an
OS-isolated, supervised worker for adversarial use; limits and default-deny
capabilities do not substitute for memory/process isolation. The checker can
independently replay candidate artifacts received from such a worker. Each
built-in tactic has its own proof budget; script adapters also limit the
number of calls. Native handler time and memory are not controlled by the ABI.
Registry instances are local, with no global registry; externally synchronize
concurrent access. The handler is copied before invocation, but a callback
must not retain borrowed request references or mutate caller input objects.

Foundation: the proof extension ABI v1 consumes HOL `FSP1` only. DTT `FSD1`
objects require the separate DTT checker, never conversion into HOL certificates.

## Whole-workspace embedding

`#include <SDK/Henpeck.hpp>` with the installed `Henpeck::henpeck`
target provides the public C++ source workspace, logic, proof, generator,
extension and ChickenML APIs. The optional QuoinTeX, Xtl and CCAMR
headers require the corresponding Libstone dependency.

`SDK/Henpeck.h` provides the C11 ABI entry points for creating an
opaque HOL/IHOL workspace, loading transactional source modules, listing
theorems, exporting exact theory/proof byte pairs through a sink, and
independently checking them with `henpeck_workspace_replay`.
Link `Henpeck::embedding`. Only axiom-free admission is enabled in the
C11 workspace; C++ host policy allows named axiom dependencies when
explicitly configured. A C sink may copy the borrowed buffers but must
not reenter or destroy the workspace while called.

Replay accepts the exact length-delimited theory and proof bytes saved from
export. It decodes the canonical theory snapshot, requires the workspace's
foundation, and checks the proof with the workspace's policy and limits.
Replay checks the judgment recorded in the proof artifact.
Replay can use a fresh workspace and works with older snapshots of the same
foundation; it neither imports declarations nor installs a theorem. Create
the checking workspace with `classical = 1` for HOL or `0` for IHOL, and use
`henpeck_workspace_error` for a failed replay's diagnostic.
