# ArchLLD loader SDK

The loader has three intentionally distinct responsibilities. `inspect` consumes an
already decoded ArchBFO object and projects ELF load segments, PE headers and
sections, or thin Mach-O segments into a common address/size/permission model.
It also extracts ELF DT_NEEDED names, PE import-descriptor DLL names and Mach-O
dylib load-command names. Inspection does not resolve or bind symbols/relocations. A
bounded, zero-initialized memory snapshot in `AddressSpace` is a guest model,
not native process memory.

```cpp
using namespace archlld::loader;
auto catalog = archbfo::load_catalog(formats);
auto image = inspect(catalog.open(archbfo::load_file(path,64u<<20)));
AddressSpace space;
auto plan = space.plan("module",image,0x400000);
space.commit(plan);
{
    auto lease = space.lease("module");
    auto bytes = AddressSpace::read(lease,lease.base(),16);
}
space.unload("module");
```

A plan captures a snapshot of the image and namespace version. Commit checks
identity and generation; in particular competing plans expire on any successful
mutation. Address ranges cannot overlap, and extent/overflow are checked before
publication. Changing the virtual base shifts the projection; it **does not**
fix up absolute addresses embedded in bytes. Read requires a readable contiguous
region; holes and zero-filled BSS tails are distinct. Lease lifetimes prevent
unloading while readers or protected host mappings are active. Namespace versions
are monotonically increasing, including after unloading and reusing a name.

## Explicit PE guest preparation

`prepare_pe(object, base, resolver)` is the distinct PE32/PE64 binding stage:

```cpp
struct Resolver : archlld::loader::GuestResolver {
    std::optional<archlld::loader::Address> resolve(
        std::string_view module, std::string_view symbol) const override {
        // Consult the host application's explicit guest ABI symbol table.
        if (module == "A.dll" && symbol == "Foo") return 0x12345000;
        return {};
    }
};
Resolver resolver;
auto prepared = prepare_pe(object, 0x150000000, resolver);
space.commit(space.plan("guest", prepared));
```

This decodes bounded PE import descriptors and named hint/name and ordinal
thunks (using `OriginalFirstThunk`, or `FirstThunk` if no independent lookup
is present). The resolver is explicit: unresolved, zero or pointer-width-
out-of-range results are errors. `resolve_ordinal` defaults to calling
`resolve(module, "#<decimal>")`; override it to distinguish ordinal imports from
literal names with that spelling. Exact IAT slot/value/module/symbol/ordinal
records are returned in `Image::bindings`. PE32 `HIGHLOW` and PE64 `DIR64`
base relocations use checked unsigned addition/subtraction rather than wrapping;
ABSOLUTE padding is ignored, all other relocation types rejected. A rebase
without a relocation directory is rejected. All fixups are bounded to mapped
regions, overlapping writes are rejected, and original file bytes are not
modified. The returned `Image` has its region addresses and entry metadata
rebased, and is fixed to that base for subsequent namespace publication.
Preparing images is transactional with respect to the namespace; the explicitly
supplied resolver itself may have side effects and is not sandboxed. The guest
entry point and imported functions are **never called**. TLS declarations and RVA-based delay-IAT eager binding are described below.
Bound-import directories, CLR images, initializer execution and foreign calling
conventions are not implemented. Prepared PE images cannot request executable
host mapping via this API.

PE inspection and export enumeration validate that the declared data-directory
count fits the optional header; an absent directory is distinct from a truncated
directory array. Inspection also rejects missing or empty import module names
and import-directory RVA ranges that exceed the 32-bit RVA space.

`HostMapping::map(lease)` maps anonymous host memory, copies initial bytes and
applies page-granular protection with `mmap`/`mprotect` or
`VirtualAlloc`/`VirtualProtect`. Region starts must align to the host page size,
regions must have disjoint page extents, and W+X is rejected. Holes are protected
no-access. Execution permission is disabled by default; the explicit `true`
option only admits the narrow ELF ET_DYN profile without dynamic/interpreter
segments, TLS or reported relocations, or an explicitly constructed image
marked position-independent by the trusted caller. This is a conservative
mapping policy, **not** a proof of position-independent machine code or an
execution environment. No entry point, constructor, TLS callback or foreign
function is executed; the SDK returns only bounded readable host addresses
valid for the lifetime of the mapping. `GuestResolver` is an abstract future
binding provider returning explicit guest integer addresses. It cannot confer
native callable semantics. Host policy failures are returned as errors; no
native security policy is bypassed.

`SystemLibrary::open(absolute_path)` delegates native dynamic loading to the
host OS (`dlopen`/`dlsym`/`dlclose`, or
`LoadLibraryExW`/`GetProcAddress`/`FreeLibrary`). A symbol lease retains the
handle until the last reference dies. Unlike managed mapping, native OS loading
can execute the library's initialization routine; only load trusted native
libraries. The SDK does not invoke arbitrary function signatures.

Limitations: PE relocation kinds beyond HIGHLOW/DIR64, actual TLS initialization,
ASLR allocator, executable call ABI, lazy binding, ELF versioned
symbol resolution, dyld shared cache/chained fixups or Wine compatibility yet.
PE/Mach-O inspection covers bounded fixture and supported ArchBFO descriptors;
fat Mach-O selection is not part of this API. Host mappings are Linux-tested;
Windows/macOS branches are provided but not executed here. The test executable
accepts the ArchBFO formats directory, optionally a real executable path and
an absolute native C library path for a symbol-leasing smoke test.

For dependency groups, create multiple plans against the same namespace
generation, then call `commit_batch`. The loader checks inter-plan overlap
and duplicate names as well as existing mappings, and publishes the entire
group at one version or none. This is a useful basis for dependency cycles
and explicit runtime import providers. `pe_exports` enumerates checked
named/ordinal PE exports and forwarder strings; a runtime resolves and
validates forwarders, API sets and exported symbol contracts itself. A forwarder
is metadata, not a callable address.

## PE TLS, delay imports and dependency-group planning

The additive overload `prepare_pe(object, base, resolver, tls_index)` reads
the PE32/PE64 TLS directory after base relocations. `Image::pe_tls` exposes
the file-backed initial bytes, zero-fill count, required alignment, guest index
slot address, optional explicitly assigned index and checked guest callback VAs.
The index slot must be writable and callbacks must refer to executable guest
regions; bounded null-terminated callback arrays and template extents are
checked. If an index is supplied, the prepared image receives its 32-bit value
in the slot. There is no host TLS allocation or callback execution. The
original three-argument SDK remains available and does not assign an index.

`Image::pe_attach` describes TLS callback declarations followed by the
nonzero executable entry RVA of a DLL. This is metadata for a potential guest
runtime; no ProcessAttach or ProcessDetach ABI is enacted and arbitrary
executable entry points are not treated as DLL initializers.

Delay imports support the RVA-based descriptor profile with independent
lookup and IAT arrays, eager named/ordinal resolution and checked writes.
`ImportBinding::delayed` identifies such bindings. Delay module handles are
checked as writable slots but not populated, and true lazy helper invocation,
unload tables, bound tables and VA-form legacy delay descriptors remain
unsupported. Ordinary timestamped imports with a valid independent lookup
table can be rebound without trusting the old IAT addresses. A distinct
bound-import directory remains rejected; no stale bound addresses are trusted.

```cpp
PEModuleProvider provider = [&](std::string_view canonical_name)
    -> std::optional<PEModule> {
    // Explicit, caller-owned catalog. Never search the host filesystem implicitly.
    auto it = modules.find(std::string(canonical_name));
    if (it == modules.end()) return {};
    return it->second; // Object, chosen guest base, optional TLS index
};
auto batch = prepare_pe_graph(space, "main.exe", provider);
space.commit_batch(batch.plans);
```

The graph is prepared atomically, publishing nothing before the caller
commits. PE module names are ASCII case-insensitive, normalized to lowercase;
extensionless forwarder module names get a .dll suffix. The provider has
explicit control over every input, chosen guest base and optional TLS index. Named and
ordinal exports resolve against the catalog and forwarder chains are checked
for cycles and bounded depth. Missing modules may use an explicitly supplied
external GuestResolver; no arbitrary search, host calls or API-set redirection
is performed. Missing exports in supplied modules are errors. Inter-module
machine types/pointer widths and address overlap are checked. Maps and file
bytes are bounded by a cumulative 256 MiB budget per graph. The plan includes
dependency-before-dependent ordering; dependency lifecycle cycles are
conservatively rejected. TLS indices supplied by modules must be distinct
within a batch; coordination across batches is the provider's responsibility.
A prepared group may be invalidated by a concurrent namespace mutation;
commit_batch checks generation again. These plans are guest bytes and integer
addresses only, not a Windows process loader or Wine replacement.


### Fixup evidence

Prepared PE images expose `Image::fixups` for every actual HIGHLOW/DIR64,
ordinary IAT, eager delay-IAT and TLS index write. Each record identifies the
rebased guest field address, original or resolved integer symbol, signed
addend, width, encoded result, unsigned absolute arithmetic mode and
operation kind. Base relocations record the original pointer and signed
base delta; a delta outside the signed 64-bit evidence range fails closed.
IAT entries record the resolver's guest address plus zero and TLS index
writes record the explicitly supplied integer plus zero. These arithmetic
records neither certify the resolver's symbol identity nor authorize native
execution.
