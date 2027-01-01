# P8Code 0.2 implementation format (P8BC 0.1-compatible extension)

This is the concretization of a subset of the supplied P8BC draft: little endian,
magic P8BC, major/minor 0/1, required and optional feature masks (u64 each),
section count u32 and directory offset u64 (36). Exactly seven directory
entries follow, each 32 bytes: section ID u32, flags u32 (zero), offset u64,
byte length u64, record count u64. Sections must be contiguous, in ID order,
with no overlaps, gaps, or trailing bytes. All vector lengths and descriptor IDs
use canonical bounded ULEB128; signed integer immediates use canonical SLEB128.
Unknown opcode bytes, reserved prefixes and unknown sections are rejected.

| ID | Name | Records |
|---|---|---|
| 1 | MANIFEST | entry function ID |
| 2 | TYPS | kind byte, arg ID, vector of variant field-ID vectors |
| 3 | SIGS | parameter type-ID vector, result type-ID vector |
| 4 | CNST | type ID and fixed 8-byte scalar bits |
| 5 | FUNC | signature ID, captures vector, locals vector, case-table vector, async flag, resume entries (pending ID+1 or zero; ready block), block count |
| 6 | BLKS | input stack length, pairs of type ID and variant+1 or zero, CODE byte offset, instruction count |
| 7 | CODE | opcode byte followed by operands from the YAML schema |

Counts are checked against actual consumption. No pointer, host address,
signature proof or producer-set verified flag exists on the wire. `decode`
only checks structural validity; `load_verified` additionally runs the
executable verifier.

## Text assembly

Whitespace-separated tokens, one directive or instruction per line, semicolon
comments. IDs are zero-based, implicit and ordered. No label relocations yet.
Unsigned fields accept decimal or 0x hexadecimal; signed LDI immediate uses
decimal. All operations use the exact mnemonic and operand order in the YAML.
Canonical disassembly round-trips exactly.

```
.features <required-mask> <optional-mask>
.entry <function>
.type own <pointee>
.type record <field-count> <field-types...>
.type sum <variant-count> <field-count> <field-types...> ...
.type closure <function>           ; FnOnce
.type fn <function>                ; shared Fn
.type fnmut <function>             ; exclusive FnMut
.type builder <element>
.type buffer <element>
.type future <result-type>
.type tx <message-type>
.type rx <message-type>
.type set64                         ; fixed domain u8 0..63
.const <type> <canonical-bits>
.sig <parameter-type-vector> <result-type-vector>
.func <sig> <capture-type-vector> <local-type-vector>
.case <block-target-vector>
.block <stack-length> <type[:variant]...>
  ...
.end
.async <sig> 0 <persistent-local-type-vector>
.resume <pending-local-ID or -> <ready-block>
.block ...
  ...
.end
```

A type vector is its count followed by that many numeric type IDs.
Builtin type IDs: 0 bool, 1 i8, 2 u8, 3 i16, 4 u16, 5 i32, 6 u32,
7 i64, 8 u64. Custom type IDs begin at 9. Constructed types (own, closure,
buffer, future, endpoints) are unique for a given constructor/argument.
Recursive nominal sums/records must recurse through an indirection.
Explicit signed LDI values are representable in i64; full u64 constants
use `.const 8 <bits>`. Integer overflow mode 0 checked, 1 wrap, 2 saturate.
Division by zero and signed MIN/-1 always trap. CMP predicates 0 eq, 1 ne,
2 lt, 3 le, 4 gt, 5 ge. SHR mode 0 logical, 1 arithmetic with zero/sign-fill
for shift counts at least the width. CONV uses the same 0/1/2 range modes.
CHK uses indices of two inclusive bound constants. LDI bool admits 0 and 1.

Frames contain parameters, captures, then locals. Lexical operations use
depth 0 and cannot name captures; captures use UP instructions. Slot numbers
include the capture range. CAL/TAL environment selector 0 means no environment.
CLNEW.HEAP environment ID equals constructor function ID, kind 0 Fn, 1 FnMut,
2 FnOnce; CALC.* references a signature ID. LDA yields a transient place; BORROW
permission 0 shared, 1 exclusive. Region 0 is the implicit activation region.
ALLOCA is only in the innermost active explicit nonzero region, one allocation
per instruction site per entry to the region; exit resets sites after verifying
there are no live places/loans, then destroys initialized scratch storage. BUF.BORROW creates a checked
slice over an initialized buffer, and SLICE.SUB never widens it.

UJP target, FJP false-block true-block, XJP case-table (last entry default;
preceding entries indexed by nonnegative i32). ADT.SWITCH case-table contains
exactly one block per variant in order, preserving/refining the sum on each edge.
A.NEW references an async function, with exactly one result and no captures;
AWAIT pending-field ready-block state must agree with the function's resume
table. TASK.YIELD uses a resume entry with no pending slot. A.RET completes an
async body. Pending/ready is managed by the interpreter's explicit heap-resident
continuation chain, not a host call stack. TIMER.NEW clock ID 0 uses virtual
monotonic time, requires a unique empty record type (unit) and future<unit>.

CHAN.NEW message type requires declared tx<T> and rx<T>. CHAN.TRY_SEND
uses a unique declared sum with variant field shapes [], [T], [T] (Ok, Full,
Closed); CHAN.TRY_RECV uses a unique declared sum [T], [], [] (Item, Empty,
Closed). These are a flattened local status ABI, not a final library ABI.
Channel queues commit only when space is available. Last sender close drains
queued items, receiver close disposes queued values. Sender clones are explicit.
The nonblocking subprofile never fabricates a zero-capacity rendezvous.

Feature bits are exactly those in the YAML. Required masks must include
dependencies; optional bits do not grant any executable capability and do not
permit required instructions to be skipped.

## 0.2 extension descriptors

The original seven-directory-section format is unchanged. The MANIFEST may
append three storage declaration vectors (global, TLS, logical task-local),
each record containing type and initializer constant ID+1 (zero = uninitialized).
An optional descriptor tail contains handlers (function, exception type, block),
native import signature IDs, witness signatures/method vectors, length-prefixed
UTF-8 text bytes, and command templates (program bytes, arity, argument slot+1
or zero for a literal, literal bytes). Empty extension tails are rejected.
Existing 0.1 objects with none of these tables keep exactly their old bytes.

`CAL.HOST` (opcode `0x6C`) encodes one unsigned LEB128 intrinsic ID and
requires the `host` profile in addition to `core`. The ID refers directly
to the following fixed signatures; there is no MANIFEST entry. Unassigned
IDs are verification errors.

| ID | Name | P8 signature | Result |
|---:|---|---|---|
| 0 | `monotonic_ns` | `() -> u64` | Nanoseconds from an embedder-chosen monotonic origin. |
| 1 | `unix_seconds` | `() -> i64` | Wall-clock Unix seconds, rounded down. |
| 2 | `stdin_read_byte` | `() -> i32` | 0–255 for a byte, -1 for EOF, -2 for an input error. |
| 3 | `stdout_write_byte` | `(u8) -> bool` | Whether the byte was accepted by the output stream. |
| 4 | `stderr_write_byte` | `(u8) -> bool` | Whether the byte was accepted by the error stream. |
| 5 | `stdout_flush` | `() -> bool` | Whether the output stream was flushed successfully. |
| 6 | `stderr_flush` | `() -> bool` | Whether the error stream was flushed successfully. |

These are synchronous host operations. The interpreter requires an explicit
grant for each ID when called; bytecode verification grants no access. The
separate positional `CAL.NATIVE` import table retains its original ABI.

Assembler additions use implicit zero-based descriptor IDs:

    .global <type> <constant-or->
    .tls <type> <constant-or->
    .tasklocal <type> <constant-or->
    .handler <function> <exception-type> <block>
    .import <signature>
    .witness <signature> <function-vector>
    .text <hex-utf8-or->
    .command <hex-program> <arity> <part-count> <s:index|l:hex-or->...
    .type char <8-or-32>
    .type enum <cardinality>
    .type array <element-type> <length>
    .type nursery
    .type taskid
    .type join <child-result>
    .type send_offer <message>
    .type recv_offer <message>
    .type timer_offer
    .type select_set <record-of-offer-types>
    .type generator <async-function> <yield-type>
    .type behavior <async-function>
    .type actor_ref <message>
    .type mailbox <message>
    .type session <protocol-record> <position> <role-0-or-1>
    .type rc <element>
    .type arc <element>
    .type gc <element>
    .type cell <element>
    .type cell_result <element>
    .type pinned <own-type>
    .type atomic <scalar>
    .type mutex <element>
    .type guard <element>
    .type regex
    .type utf8
    .type command_template <record-of-utf8-argument-types>
    .type command
    .type process_cap
    .type process
    .type pipe
    .type event_cap
    .type waker

Additional type kinds append to model.hpp. Async body and generator descriptors
use the FUNC async bit; generator bodies are identified by their unique generator
type with the yield metadata. Endpoint metadata stores position and role, not
field types. Arrays hold repeated homogeneous fields. Region closures are
ephemeral. CELL.BORROW returns a special linear transient cell_result<T>,
variant 0 containing the loan, variant 1 containing no payload.

Result types use exact unique declared structural layouts: TaskOutcome<T> is
sum [T], [], [] (Ready, Failed-reserved, Cancelled); nursery completion is unit.
A.POLL is sum [Future<T>], [T] (Pending, Ready); GEN.NEXT is
sum [Y, Generator], [R] (Yield, Done). For CHAN.SEND use record [Tx<T>,SendStatus<T>],
CHAN.RECV record [Rx<T>,Option<T>], with Option<T> sum [], [T]. Actor operation
results substitute ActorRef or Mailbox for Tx or Rx. A select layout is a record
of offer types; Choice has one variant per offer, containing the winner result
followed by other offers in original order. Timer offers yield unit; cancelling
one returns its original u64 deadline.

Session protocol layout is a record of tx<T> / rx<T> type IDs as directions from
role 0; role 1 is its dual. Each successor endpoint state has a declared type.
SESSION.ADVANCE 0 sends, 1 receives; its future returns sum
[successor, received payload if any], [] (Committed, Aborted). Receiver and
sender advance atomically. Aborts consume old endpoints in the explicit abort
contract. Actor behavior IDs are function IDs and actor bodies take
[State, Mailbox<M>] and return unit. BECOME consumes replacement state/behavior
and transfers its mailbox in frame slot 1.

Native imports use explicitly registered callbacks by import index. Arguments
and ordinary results are canonical scalar bit patterns. A callback can return
an event/process capability ID only if a provider is granted by the embedder.
No module constant may encode these capabilities. Waker descriptor constant 0
is an inert local scheduler token usable for polling in an async body.
EVENT.WAIT registers event kind and u64 with the selected provider and returns a
future<u64>. Process operations use opaque provider-owned handles: spawn returns
sum [Process],[i32 error]; wait returns record [Process,i32 exit-status]; pipe
returns sum [Pipe],[i32 error]; terminate returns sum [],[i32 error]. The process
owner survives wait/pipe/terminate and all capability tokens remain explicit.

Memory orders: 0 seqcst, 1 relaxed, 2 acquire, 3 release, 4 acquire-release.
Nonzero modes require memorder; illegal load/store/CAS combinations are rejected.
RMW operations 0 add, 1 sub, 2 and, 3 or, 4 xor, 5 exchange. Mutex leases clone
explicitly, LOCK awaits a unique guard, and the protected value can be projected
as field 0. Guard drop or UNLOCK releases the lock. A guard may not persist
across suspension.

Regex syntax profile 0 and flags 0 select the byte engine. RX.COMPILE returns
sum [Regex],[i32 error], RX.FIND returns Option<record [u64,u64]>. Command binding
shape is a record of utf8 argument types; CMD.BIND returns sum [Command],[i32 error].
No literal implicitly executes a shell.
