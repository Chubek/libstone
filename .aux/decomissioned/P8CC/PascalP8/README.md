# Pascal-P8 0.1

Pascal-P8 is a statically typed Pascal dialect for P8Code 0.2. Its Shiba30
profile parses source into a byte-spanned Pascal-P8 AST. A semantic provider
resolves types, routine signatures and storage places and lowers the AST into
[P8IR](../P8IR/README.md). The P8 verifier checks a selected preview, including
unused routines and intrinsic contracts. Wetstone analyzes the verified CFG,
then MLVM emits canonical P8Code. Machina executes supported scalar frames
alongside the P8 interpreter.

## Quick start

From this directory:

    make check
    build/pascal-p8 run examples/arithmetic.p8pas
    build/pascal-p8 assembly examples/ownership.p8pas
    build/pascal-p8 compile examples/async.p8pas build/async.p8
    build/p8code/p8code verify build/async.p8
    build/p8code/p8code run build/async.p8
    build/pascal-p8 --trace-pipeline --diagnostics=json check examples/arithmetic.p8pas
    build/pascal-p8 --rewrite --trace-pipeline check examples/assert.p8pas
    build/pascal-p8 lint examples/arithmetic.p8pas

Or configure the parent P8CC directory with CMake and run CTest.
The existing aggregate Libstone option LIBSTONE_BUILD_P8CC enables both
libraries. Pascal-P8 builds Shiba30 from the repository if a parent build has
not already configured it. See [Shiba30's build notes](../../../cornerstone/Shiba30/README.md)
for build dependencies. Pascal-P8 uses identity preparation and a native
language-specific parser, with Shiba30 scripting and imports disabled.

Syntax, semantic and flow reports use Shiba30/LibDiag. Wetstone's bounded
intraprocedural analysis can report provable zero divisors, checked overflow,
failed range checks and infeasible branch successors. It forgets facts at
opaque effects and suspension boundaries. Flow warnings are advisory; P8Code
verification remains authoritative. Pass `--repair` before
the command to try machine-applicable edits on a private copy of the input.
An edit is used only when it is the unique successful candidate in the bounded
search and a fresh run of the full pipeline accepts it. Without `--repair`,
suggestions are inspection-only.
Repair never writes back to the source file.

For AMD64 ELF assembly, enable `-DPASCALP8_BUILD_NATIVE=ON` and use
`pascal-p8-native` on the `.p8` object emitted by `pascal-p8 compile`. See the
[ArchML backend notes](native/README.md) for generator dependencies,
supported operations and linking. You can run `p8code optimize` on the
object before either native compilation or interpretation.

A small source program:

    program Demo: integer;
    function add(x: integer): integer captures (bias: integer);
    begin
      return x + bias
    end;
    var f: closure of add;
    begin
      f := closure(add, 40);
      return call(move(f), 2)
    end.

This emits a real closure type, environment, CLNEW.HEAP, TAK, CALC.O and RET.
The result is 42 when run with the existing P8 interpreter.

A stackless asynchronous program:

    async program Demo: integer;
    async function worker(x: integer): integer;
    begin
      yield;
      return x + 2
    end;
    var value: integer;
    begin
      value := await worker(40);
      return value
    end.

Here A.NEW creates a typed future, AWAIT allocates a persistent frame slot
and resume descriptor, TASK.YIELD suspends cooperatively, and A.RET completes
the frame. Neither example requires a second runtime.

## Source semantics

* Case-insensitive ASCII identifiers; whitespace, brace comments, (* comments *),
  and // line comments; Pascal single-quoted UTF-8 strings with doubled quote.
  Shiba30 source input excludes raw NUL bytes.
* Fixed-width integer types, boolean, char (8-bit), unicodechar, structural
  enumerations and 64-element sets of byte. integer = i32, longint/int64 = i64,
  byte = u8, word = u16, cardinal = u32, qword = u64. Untyped decimal
  integer literals are signed i32; typed literals such as u64(18446744073709551615)
  and i64(-9223372036854775808) retain the full bit range. Arithmetic is checked
  by default; wrapping and saturating are explicit statement scopes.
* Scalar/ordinal locals start at zero (sets are empty); owners, records, arrays,
  strings, futures and other non-Copy values start uninitialized. Explicit
  initializers evaluate once in declaration order. Copy assignment replaces an
  existing value. Owner assignment initializes; use replace to dispose the old
  owner and install a new value. init initializes a moved/uninitialized slot,
  including a Copy slot. A plain reading of an owner is rejected; move(x)
  consumes it, clone(x) uses a P8 Clone contract, and drop move(x) releases it.
* Record/array construction, fields, indexing, direct and projected moves and
  reinitialization. P8 treats aggregates as linear, even if all fields are Copy.
  Record fields of the same type can be grouped, for example `x, y: integer;`.
  Indirection types and recursive sums are represented by real P8 descriptors.
  Structural layouts, not source names, determine equality. Identical record
  and sum layouts must use the same named fields/variants if names are supplied.
  A recursive declaration reserves a type ID and requires an aggregate body;
  inline recursive cycles fail verification. Recursion through own is supported.
* if/else, while, repeat/until, inclusive for/to/downto, begin/end, exhaustive
  case over sums, direct/recursive calls, explicit tailcall, and synchronous
  forward declarations. Routine result assignment supports both the function
  name and result; scalar result slots have deterministic zero defaults.
  A routine with no explicit return or result assignment is rejected unless
  it returns unit. Non-Copy result initialization is verified on every path.
  Boolean and/or/xor are eager (not short-circuit). No implicit integer
  promotions; use a typed conversion such as i64(x). Division is div.
  `assert(condition)` evaluates one Boolean expression and takes P8 trap 4
  if it is false.
* Explicit capture lists describe by-value environments, and move(...) in a
  capture expression transfers ownership. FnOnce (default), Fn (captures
  shared) and FnMut (captures mut) map to P8 closure type descriptors. invoke
  borrows a reusable closure; call consumes one. The P8 verifier rejects
  escapes of stackclosure values. The named witness table is typed and
  checked before CALV dispatch.
* Every return and branch join must have compatible initializedness and loans.
  Owners must be moved or dropped before return. Case arms consume the sum;
  bind their fields into existing locals. A linear field is initialized, a
  Copy field replaced. The verifier rejects incompatible join states even
  where the source condition could make one branch unreachable.

## Source-to-P8Code mapping

| Source construct | P8Code lowering |
| --- | --- |
| variable, assignment, move, replace | LOD/STR/TAK/REPL; FRAME or UP variants |
| global, threadvar, taskvar | globals/TLS/task-local tables and GLOD/GLDA/TLS.LDA/TASK.LDA |
| record and array constructors, unpack | REC.NEW/REC.UNPACK |
| sum constructor, exhaustive case | ADT.NEW/ADT.SWITCH/ADT.UNPACK and case-table refinements |
| field/index place, projected move | LDA/P.FIELD/P.INDEX/P.LOD/P.TAK/P.STR/P.REPL |
| borrow(place), borrow_mut place := expr | BRS/BRM/RLOD/RREPL/BEND |
| stack_value(T, expr) | REG.ENTER/ALLOCA/BINIT/RINIT/RLOD/BEND/REG.LEAVE |
| box/unbox, pin/unpin | BOX/UNBOX/PIN.NEW/PIN.INTO |
| buffer_new<T>, buffer_put, buffer_seal | BUF.NEW/BUF.PUT/BUF.SEAL |
| slice_get, slice_len, slice_subget, slice_set | SLICE.MAKE/BUF.BORROW/SLICE.SUB/SLICE.GET/R.INDEX/RREPL/SLICE.END |
| rc_new, arc_new, gc_new, clone, read_managed | RC.NEW/ARC.NEW/GC.NEW/CLONE/R.FIELD/BJOIN |
| cell_new, cell_read, cell_write | CELL.NEW/CELL.BORROW and checked success/error case |
| safepoint | SAFEPOINT |
| function calls, tailcall | CAL/TAL |
| assert | FJP and TRAP |
| closure, stackclosure, call, invoke | CLNEW.HEAP/CLNEW.STACK/CALC.O/CALC.S/CALC.M |
| captured values | UPLOD/UPTAK/UPSTR/UPREPL/UPLDA |
| witness / witness_call | witness table and CALV |
| try variable do ... except ..., raise, defer | TRY/ENDTRY/RAISE/DEFER |
| async functions, await, yield, timer | A.NEW/AWAIT/A.RET/TASK.YIELD/TIMER.NEW |
| generator functions, next, yield value | GEN.NEW/GEN.NEXT/GEN.YIELD/GEN.RET |
| nursery, spawn, join, cancel, close_nursery | NURS.ENTER/TASK.SPAWN/TASK.JOIN/TASK.CANCEL/NURS.EXIT |
| channel<T>, mobile_channel<T>, clone_sender, send/receive, try_send/try_receive, close_sender/close_receiver | CHAN.* and opt-in mobile-name profile |
| offer_send, offer_receive, offer_timer, select, cancel_offer | OFFER.* and SELECT.*; explicit loser recovery |
| actor procedure, spawn_actor, actor_self, tell/try_tell, receive, become | ACTOR.* |
| protocol record, session<P,state,side>, open_session<P>, session_send/receive | SESSION.NEW/SESSION.ADVANCE with dual endpoint descriptor |
| atomics, atomic_load/store/add/cas | AT.LOAD/AT.STORE/AT.RMW/AT.CAS with checked memory orders |
| mutex_new, lock, unlock | MUTEX.NEW/LOCK/UNLOCK |
| regex, regex_match, regex_find | UTF-8 constant, RX.COMPILE/RX.ISMATCH/RX.FIND |
| shell('program','arg'...), command_template, bind_command | command descriptor and CMD.BIND |
| native function, process_spawn/wait, event_wait | CAL.NATIVE/PROC.SPAWN/PROC.WAIT/EVENT.WAIT |
| typed intrinsic declarations | allowlisted ordinary-value instructions, validated even if unused |

Hosted intrinsics use a symbolic name in the same declaration syntax:

```pascal
intrinsic byte_in(): integer = 'host.stdin_read_byte'();
```

The compiler checks the signature and emits the corresponding fixed P8
intrinsic ID. Grant host operations at run time with `--host-intrinsics`
or with an embedder's `HostServices`. See the [standard library](../stdlib/README.md)
for the available clock and byte-I/O operations and their Pascal wrappers.

The optional P8 features and transitive prerequisites are derived from emitted
opcodes and types, rather than blindly granting all features.

## Embedding

C++:

    #include <pascalp8/compiler.hpp>
    auto module = pascalp8::compile(source);
    auto bytes = p8code::encode(module);
    auto result = p8code::Interpreter(module).run();

Compile directly to canonical bytes with `pascalp8::compile_object(source)`.
`pascalp8::translate(source, options)` exposes the stage trace, structured
diagnostics, verified module and object bytes (when successful).
`pascalp8::lint(source, options)` exposes the same diagnostics without
emitting object bytes.
Set `CompileOptions::rewrite` to run the `asdl-rewrite` stage after parsing
and before semantic lowering. Its built-in ASDL pattern rules fold closed
Boolean expressions with `not`, `and`, `or`, `xor`, `=` and `<>`. The stage
retains source spans and preserves eager evaluation and branch checking.
The same option enables P8IR's verified scalar expression rewrites.
Set `CompileOptions::repair` to opt in to validated repairs and retrieve the
accepted source in `FrontendResult::repaired_source`. `Diagnostic` carries
line and column where known. C++ embedding supports host providers through
the existing Interpreter constructor. The installed CMake target is
PascalP8::PascalP8, via find_package(PascalP8 CONFIG REQUIRED).

C11: include <pascalp8/pascalp8.h>; pascalp8_compile accepts explicit source
length, a caller-owned diagnostic buffer and a two-pass object output buffer.
The returned object is accepted by p8code_load, and scalar results can be
obtained with p8code_run. No C++ exception crosses the C boundary. Linking
uses PascalP8, P8Code, Shiba30, ASDL and the C++ standard runtime.

## Explicit boundaries

This is an executable language profile, not ISO Pascal or a claim that every
P8Code operand has surface syntax. There are no reals, unrestricted Pascal
pointers, historical file I/O, goto, separate compilation, generic routines,
automatic lexical capture inference, arbitrary nested routine declarations or
standard Pascal units yet. Forward declarations are synchronous/noncapturing.
User-defined types are structural; general polymorphic closure signatures
remain outside the P8Code concrete-target closure model.

Borrowing is scoped to the exposed operations; no storable or escaping loan
values. Managed dereference is Copy-only, and conflicting cell reads/writes
trap in this surface profile. Stack allocation provides a bounded temporary
region and returns Copy values; it does not return addresses. Mutable slice
element updates and subslice reads are supported; arbitrary retained fat
pointers, split/join and general reborrow scripting are not yet exposed as
first-class source constructs. P8Code remains the authoritative alias checker.
Suspension expressions and cell-result switching must occur at an empty
operand-stack boundary (e.g. assignment RHS, return, standalone call or case
scrutinee); split nested expressions into locals if verification rejects them.

Concurrency is exactly the P8Code cooperative single-worker reference model.
No OS thread spawning or distributed actor transport is implied. Session
protocols are finite dual sequential action lists. Checked exceptions are
same-function typed raises, not a general cross-function exception system.
The regex profile is bounded, capture-free byte regex, with UTF-8 input;
shell literals are structured exact argv plans, not implicit shell evaluation.
Native and process/event execution requires an explicitly supplied HostServices
provider; the standalone CLI grants none. See P8Code's README for all runtime
limits. The optional ArchML backend covers a synchronous scalar subset;
programs requiring the full P8 runtime can run in the interpreter.

Source/token/descriptor/nesting/instruction limits and P8 verifier/runtime
budgets reject oversized or malformed programs. Compile does not execute
the user's program, and the CLI cannot grant a host capability by syntax alone.
