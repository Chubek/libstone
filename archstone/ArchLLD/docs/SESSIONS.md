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
