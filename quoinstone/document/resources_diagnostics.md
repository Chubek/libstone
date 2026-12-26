# Structured diagnostics and resource policy

The semantic QuoinTeX document compiler returns the legacy error string
and a structured `Result::diagnostics` collection. The corresponding
`Result::sources` records immutable text snapshots; `include_edges`
records document/loader dependencies even on an unsuccessful compile.
Successful documents also include these relationships in their graph.

Directly lexed unchanged source tokens retain original file IDs and byte
offsets. Unknown structural commands can produce speculative alternatives
ranked with Firestone LibRepair's bounded edit distance. LibDiag fixes are
guarded by exact snapshot, revision and expected bytes. Preview a fix
using `firestone::diag::preview_fix(result.sources, fix)`; this changes
neither source files nor compiler state. Suggestions require an
independent recompile and review. For transformed/generated tokens or
diagnostics without a reliable original span the compiler does not invent
a source edit. Original, unambiguous node origins are recorded where the
structural syntax survives unchanged; other nodes have empty spans and
unknown provenance. A diagnostic sink can receive structured errors.

By default, document-directed file reads are restricted to the document
directory, explicitly configured TeX library, and bundled library.
Nonempty `ResourcePolicy::roots` replaces this default allowlist.
`restrict_roots=false` with no roots is a deliberate trusted-host override.
Canonical paths must be contained in an allowed root; symbolic links
cannot escape it. Linux verifies the opened regular file descriptor's
canonical path before issuing any read, and rejects path changes. On
other systems strict built-in filesystem reads fail closed.
Host-selected format and format-script paths can be read under the
implicit default policy, but they do not grant directory access to
document includes. An explicit allowlist constrains host paths too.
Environment search paths do not grant roots outside the default list.

Per-resource and total bytes, include depth, canonical recursion and
snapshot consistency are checked. The optional trusted host
`ResourcePolicy::read` callback receives only a canonical existing
allowed path and its output is size checked; the host owns callback
execution and any allocation/I/O it performs. The resource policy is
not an operating-system sandbox for trusted Lua/Txl or host callbacks,
nor a complete policy for every legacy C/graphics/output driver.
