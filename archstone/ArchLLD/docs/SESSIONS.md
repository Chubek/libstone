# Incremental link sessions

`archlld::SessionStore` stores logical linking sessions and their immutable
inputs and outputs in a single real ZethaDB `zetha::log::ZethaLog` journal.
Every artifact is SHA-256-addressed; every snapshot is an append-only event
containing its complete input/output dependency map. An event's ZethaLOG
sequence number is its revision. Artifact records consume sequence numbers
too, so snapshot revisions need not be consecutive.

```cpp
#include <archlld/session.hpp>
using namespace archlld;

SessionStore db("build/.archlld");
auto base = db.head("main"); // revision 0 if not created
auto object = db.put("binary object bytes");
auto result = db.put("linked bytes");
auto next = base;
next.inputs["main.o"] = object;
next.outputs["a.out"] = {result, {{"main.o", object}}};
auto committed = db.commit("main", base.revision, next);

auto branch = db.fork("debug", committed.revision);
auto edit = db.head("main");
edit.inputs["main.o"] = db.put("changed object bytes");
auto rebuilt = db.commit("main", edit.revision, edit);
// rebuilt.outputs has no a.out: its dependency changed.
auto delta = SessionStore::compare(committed, rebuilt);
auto restored = db.restore("main", rebuilt.revision, committed.revision);
auto bytes = db.get(restored.outputs.at("a.out").artifact);
```

Names in one snapshot share a namespace for inputs and outputs. An output
contains an artifact ID and dependencies mapping logical input or output
names to the exact artifact IDs used to derive it. Supply all dependencies,
including compiler/profile/options manifests and other relevant linking
inputs, as immutable input artifacts. The store cannot infer unstated
dependencies; the linker integration must record them.

A commit automatically drops outputs whose dependencies are absent or have
different artifact IDs. It propagates invalidation transitively along
output dependency edges, preserving unaffected reusable outputs. Remaining
dependency cycles, input/output name conflicts, and references to unknown
artifact IDs are rejected. An output without dependencies is an explicitly
independent artifact. The linker should compute the needed replacements, call
`put` for newly linked artifacts, populate `outputs`, and commit with the
revision it originally observed.

## Journal, locking and history

* `head(name)` returns a snapshot, or an empty unpublished revision 0.
* `commit(name, expected, next)` checks the current revision while holding the
  store lock. A stale revision cannot overwrite a concurrent commit.
* `fork(new_name, revision)` creates a named session from an existing revision.
  It records the source revision as its parent; no bytes are duplicated.
* `restore(name, expected, revision)` publishes the chosen historical state as
  a new event, preserving later history. Its parent is the previous head;
  the selected historical revision is stored separately as its source.
* `history(name)` returns that session's snapshots in ascending sequence order.
* `snapshot(revision)` resolves an immutable historical snapshot.
* `compare(a,b)` returns sorted added, deleted, or altered input and output
  names, checking output dependency metadata as well as output artifact IDs.
* `put_many` and `get_many` preserve order and duplicates while replaying only
  once under the same lock. `put_many` checks all artifact sizes before writing,
  but each new artifact is a separate durable event: an I/O or capacity error
  can leave a prefix stored. Retrying is safe because puts deduplicate by
  content. These methods do not publish a snapshot or make a batch transaction.

All operations reopen/replay the actual ZethaLOG journal under an OS advisory
exclusive lock (POSIX flock, Windows LockFileEx). Independent cooperating
processes and threads share one store. Processes bypassing this API must not
write the journal or remove its lock file. Record payloads use a versioned,
bounded binary codec; replay validates SHA-256, event lineage, references,
dependency freshness, and sequence continuity. ZethaLOG handles framing,
CRC32, segment rollover and recovery of a partially written active tail. Each
append requests its FsyncOnAppend durability mode. A storage I/O failure
after append can still leave an uncertain outcome; reopen and inspect history
before retrying a failed commit.

This implementation deliberately has no journal retention/garbage collection:
historical snapshots and content are preserved. Artifact puts and snapshot
commits are distinct atomic events; a failed commit can leave an unreferenced
artifact available for reuse. Every artifact is at most 16 MiB minus framing
and identifier overhead, each record is bounded by the ZethaLOG 16 MiB frame
limit, and the current replay profile caps at 512 MiB and one million events.
It replays the full journal per operation for cross-process consistency; a
future persistent index/checkpoint can reduce this cost, and chunked
artifacts can lift the record-size ceiling. There is no remote multi-host
locking, authentication or cryptographic journal signature. The lock and
digest checks assume a trusted local filesystem. Windows compilation was
not exercised by the POSIX test suite.

The payload format remains `ALLD1`; batching changes neither records nor
sequence semantics, so existing journals remain readable. An unknown payload
version is rejected rather than interpreted as an empty store.

## Native incremental linking

The session linker now persists actual parsed ArchBFO objects and resolved
section fragments, not merely inspection reports. An identical complete
request still returns the previously verified image. When the request
changes:

1. Each ELF input, archive container, and individual archive member is looked
   up by SHA-256 of its exact bytes, normalized format descriptor, parser
   limits and cache schema version. A hit restores the parsed metadata and
   entities without decoding the object again. Its native bytes are retained
   and linker-specific validation still runs. Changed archives can reuse
   unchanged member parses.
2. Global symbol resolution, archive extraction, GC, section layout and
   relocation expressions are recomputed against the full current input
   set. Each nonempty allocated section fragment is keyed by its original
   payload, extent and ordered resolved relocation offsets, widths and values.
   The cache therefore misses when an edited object changes code or data,
   or a layout/symbol movement changes a dependent relocation's encoded bits.
3. On a fragment hit, raw bytes and every relocated field are checked against
   the current inputs; the existing relocated fragment is copied rather than
   patched again. On a miss, the fragment is constructed and relocated, then
   persisted. ELF output and proof claims are independently rebuilt/verified.
4. Only the current request's used cache entries are published with the
   snapshot. A fork inherits those immutable entries. Artifact records remain
   in historical revisions. Records too large for ZethaLOG's record limit
   are not cached at the fragment/parsed-record layer.

The C ABI report on relinks includes `reused_input_analyses` and
`rebuilt_input_analyses` (top-level inputs, now actual parse operations),
`reused_parsed_objects` and `rebuilt_parsed_objects` (including archive
members), and `reused_fragments` and `rebuilt_fragments` (nonempty allocated
sections). These count real cache accesses, not inferred dependencies or
estimated speedups. The C++ `incremental_link` API also exposes these counters
in the result and accepts trusted, application-supplied cache callbacks.

Layout stays stable for same-size/alignment edits preserving the selected
input and section order. Growing or moving a section may shift subsequent
addresses; all affected relocations are recomputed and cache-keyed. There is
no reserved-slack layout, stable-address guarantee across arbitrary edits,
incremental global symbol-table patching, or proof-certificate reuse on a
changed request. Cache reuse avoids decoding and emitting unchanged
fragments, but the current persistent store replays the journal and performs
full global analysis so wall-clock speedup depends on workload.
