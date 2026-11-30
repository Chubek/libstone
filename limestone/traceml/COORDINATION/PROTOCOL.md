# TraceML worker coordination protocol (v1)

Six workers plus a supervisor coordinate through a single message bus. The bus
has two transports, tried in order:

1. **Unix-domain socket broker** — `$TRACEML_IPC_ROOT/broker.sock`
   (default root `/mnt/warble/tempdir/opencode/traceml-ipc`).
2. **Durable atomic filesystem mailbox** — `$TRACEML_IPC_ROOT/mailbox/<recipient>/`.
   A message is written to a private temporary file, `fsync`ed, then `rename`d into place,
   and the directory is `fsync`ed. Delivery therefore survives a crashed sender
   and never exposes a partial message.

Every accepted message is also appended to `$TRACEML_IPC_ROOT/messages.jsonl`
under an exclusive `flock`, which is the durable coordination record committed
into this directory at integration time. Message IDs deduplicate retry
delivery; sequence numbers are local to a sender.

## Envelope

```json
{
  "v": 1,
  "id": "<uuid4 hex>",
  "seq": 17,
  "sender": "w3",
  "recipient": "w4",
  "type": "proposal",
  "subject": "trace IR guard encoding",
  "body": "free text",
  "refs": ["<id of earlier message>"],
  "ts": "2026-11-30T14:21:27Z"
}
```

* `sender` / `recipient` ∈ `w1 w2 w3 w4 w5 w6 supervisor`.
* `seq` is a per-sender monotonic counter persisted in `seq/<sender>`.
* `type` ∈ `proposal dependency_request progress diagnostic blocker ack decision`.

## Message types

| Type | Meaning | Expected reply |
| --- | --- | --- |
| `proposal` | A proposed change to a shared interface or file ownership. | `ack` or `decision` |
| `dependency_request` | "I need X from you before I can land Y." | `ack`, then `progress` when delivered |
| `progress` | Milestone / status update, no reply required. | none |
| `diagnostic` | A defect or inconsistency found in another subsystem. | `ack` |
| `blocker` | Work stopped; needs a decision or a dependency. | `decision` from supervisor |
| `ack` | Acknowledgement, optionally with conditions. | none |
| `decision` | Binding ruling from the supervisor. | none |

## Rules

1. **Propose before implementing an incompatible change.** Any change to a file
   you do not own, to a shared header's existing fields, or to another worker's
   public signature requires a `proposal` and an `ack`/`decision` first.
2. **Additive changes are pre-authorised** for `traceml/trace_ir.hpp` (new
   opcodes appended, new fields appended) and `traceml/cesk_theta.hpp` (new
   opcodes appended at the end of the enum). Anything else needs a proposal.
3. **One owner per file.** Ownership is listed in `DEPENDENCIES.md`.
4. **Report progress at each milestone** with `progress`; report defects in
   another subsystem with `diagnostic` rather than editing that subsystem.
5. **Blockers are blocking.** Send `blocker` immediately; do not idle.
6. **Never fabricate a dependency.** If a message says a capability exists,
   the recipient may rely on it only after an `ack` from the owner.

## Commands

```sh
COORD=/mnt/warble/tempdir/opencode/traceml-ipc/coord.py

# send
python3 $COORD send --from w3 --to w4 --type proposal \
  --subject "guard exit encoding" --body "..." --ref <message-id>

# read (and mark read)
python3 $COORD recv --as w3 --unread --mark

# full durable log
python3 $COORD log
```

`recv --mark` advances the per-worker cursor so that `--unread` is meaningful.
Reading never deletes the durable record.

To start a new bus, set `TRACEML_IPC_ROOT` to a private local directory and
run `python3 limestone/traceml/COORDINATION/coord.py broker` in a separate
process. Use the same root for clients. Without a running broker clients
deliver through the mailbox.
