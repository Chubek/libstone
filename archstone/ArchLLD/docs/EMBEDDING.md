# C11 and C++20 embedding SDK

All declarations in `archlld.h` from release 0.1 remain ABI v1. New
`archlld/embedding.h` adds a versioned discoverable function table.
Call `archlld_get_embedding_api(ARCHLLD_EMBED_ABI_VERSION)` once when
dynamically embedding the library, check the returned version/size, and
retain the loaded library until every borrowed pointer and callback is
finished. Contexts are single-thread-affine; the C++ facade retains the
context as long as a dependent owning handle exists.

```c
#include <archlld/embedding.h>

archlld_context *ctx = archlld_open(formats);
archlld_prepare_options p = archlld_default_prepare_options();
p.format = "pe64";
p.use_preferred_base = 0;
p.base = 0x150000000ULL;
archlld_prepared_image *image = NULL;
/* resolve is a callback supplied by the embedding runtime. */
if (!archlld_prepare_image(ctx, &input, &p, resolve, user, &image)) {
    archlld_image_info info;
    archlld_prepared_image_info(image, &info);
    for (size_t i = 0; i < info.regions; ++i) {
        archlld_region_view region;
        archlld_prepared_image_region(image, i, &region);
        /* region.initialized_size bytes, zero-fill to region.size */
    }
    archlld_prepared_image_free(image);
}
archlld_close(ctx);
```

All views and strings borrow the immutable prepared image; copy them if
they outlive its handle. Preparation is different from inspection. The
inspection projection does not bind imports or rebase pointers and cannot
be sent to a materialization provider. For compatibility it can be published
in a virtual namespace for inspection; that does not make it prepared or bind
its imports. When proof evidence is present, namespace planning replays it
before accepting the plan. Structural-only preparation remains an explicit
opt-in and is not reported as proof-checked. Preparation supports the profiles
documented in the ELF, PE and Mach-O guides. The resolver is supplied by the
embedding (guest addresses, not native function pointers). It may not
reenter the context. A PE TLS index is explicitly supplied through
`has_pe_tls_index` and `pe_tls_index`. Ordinal requests use the established
`#N` spelling in the C callback.

The default proof-required preparation records each supported applied
field fixup and builds genuine FSP1 arithmetic certificates and region
layout certificates. Query `archlld_prepared_image_fixup` and
`archlld_prepared_image_layout_proof` for evidence, and call
`archlld_prepared_image_verify` to rederive the exact judgments and verify
the final field bytes independently. Setting `proof_required=0` requests
structural-only mode; the engine does not report it as proof-checked.
The evidence verifies concrete arithmetic, not the resolver's authority,
the correctness of arbitrary guest code, all ABI semantics, or OS state.

## Transactional memory provider

The memory-provider ABI is versioned independently. Supply every callback.
After successful begin, all regions are reserved, initial bytes written,
zero tails established, then final guest permissions applied. The engine
rejects overlapping or W+X regions. Any subsequent callback failure
invokes abort exactly once. Begin failure must leave no provider state;
commit failure must leave the staging state abortable. The provider owns
external transactional semantics and must not expose staging memory
prematurely. The library never executes a prepared image, intentionally
does not bypass native page or signing policies, and never treats a
guest virtual address as a host function pointer. To activate the module,
the runtime must apply its specific ABI and initialization policy.

The C++ `archlld::embed::Engine` RAII layer wraps the C ABI, including
`link`, `link_ex`, `inspect`, `prepare`, sessions, source lookup, and
system-library leases. Implement `embed::MemoryProvider` to supply a
transactional address-space provider. C++ callback exceptions are
translated across the ABI and rethrown at the API boundary.

```cpp
#include <archlld/embedding.hpp>
using namespace archlld::embed;

Engine engine(formats);
auto image = engine.prepare(input, &options, resolve);
image.verify();
auto space = engine.address_space();
auto plan = space.plan(image);
space.commit(plan);
{
    auto lease = space.lease(input.name);
    auto result = lease.read(image.info().base, 16);
    auto bytes = result.bytes(); // owned by result
}
space.unload(input.name);
```

Alternatively use the native host mapping provider in `loader.hpp`.
A PE dependency group is planned through `archlld_prepare_pe_group` or
`AddressSpace::prepare_pe_group` from a caller-owned module provider.
It returns dependency order and inspectable proof-checked module plans;
`commit` publishes the entire group at one namespace version. No implicit
filesystem search occurs. The graph rejects unavailable imports, incompatible
module machines, cyclic forwarding and ambiguous cyclic initialization.
Quiescent replacement plans reject active leases both at planning time and
commit, and do not migrate foreign runtime state.

TLS blocks are created as initialized bytes plus specified zero-filled
tail through `archlld_prepared_image_tls_block`; the returned alignment
is a guest allocation requirement, not a guarantee of placement in native
OS TLS. Lifecycle event metadata records supported init/fini and callback
addresses; invoking them under the proper calling convention remains
the embedding runtime's task.

## Extended linking policy

`archlld_default_link_config()` initializes a versioned extended
configuration. Its `core` retains all ABI-v1 options; new controls include
`preserve_debug`, per-section minimum alignment, retained sections and
section ordering. Call `archlld_link_ex` or `archlld_session_link_ex` (the
C++ facade has corresponding `link_ex` methods). These changes participate
in the session cache fingerprint. The C CLI `--strip-debug` provides the
explicit no-preservation profile.

`archlld_debug_report` and `archlld_debug_source` use Yellowstone's genuine
qdwarf reader. Source paths are data, never automatically opened; lookup
uses link-time virtual addresses. Apply the actual guest load bias in
the runtime. See `docs/DEBUG.md`.

See `docs/IPC.md` for the C/C++ and Python service API, including isolated
local processes and owner-configured sessions.
