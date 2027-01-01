# Pascal P8 — A portable, ownership-aware P-machine

**Design specification, version 0.1 (proposal).**

Pascal P-Code 8, abbreviated **P8**, is a new portable intermediate instruction language and abstract execution machine inspired by the Pascal-P lineage and the UCSD p-System. It is not a claim that an existing Pascal-P8 standard, interpreter, or binary format exists.

The objective is to retain the desirable properties of P-code — compact stack-oriented instructions, lexical scope, well-defined calls, portable program representation, a small interpreter — while making higher-order functions, lifetime-aware memory, algebraic data types and concurrent computation first-class.

P8 is deliberately a **compiler target**, not merely an extended Pascal source language. Pascal is its historical starting point; an ML, Rust-like, Scheme, functional, object-oriented or process-calculus frontend may target it.

---

## 1. What P8 inherits and what it changes

The design is grounded in the supplied source and documentation, not in an assumption that all P-code dialects are identical.

| Predecessor | Observed design | P8 treatment |
|---|---|---|
| Pascal-P2 | Compact typed stack computation; lexical addressing; `MST`, `CUP`, `ENT`, `RET`; in the supplied interpreter the mark contains four storage locations, not five. | Preserve stack computation and lexical addressing, make frame layouts explicit and machine-independent. |
| Pascal-P4 | `PC, SP, MP, NP, EP`; static/dynamic links, saved extreme pointer, result and return address; typed loads and operations. | Preserve the logical registers; distinguish lexical environment from calling frame; validate stack depth before execution. |
| Pascal-P6 | The supplied compiler's instruction-description table already includes indirect and virtual calls, exception frames, active-variant checks, complex pointers and `MPC` (make fat pointer), plus vector/container operations. | Generalize these into typed closures, formal ownership, algebraic sums, exception cleanup and capability-bearing references. Do not claim that P6 lacks fat pointers or indirect functions. |
| UCSD p-System | Code segments, segment dictionaries and reference/relocation records; SIBs, E-RECs and environment vectors, TIBs, per-task stacks and ready/semaphore queues. | Modules with verified symbolic references; execution environments, task control blocks and event scheduling, including stackless tasks. |

Evidence:

- User-supplied **Pascal-P2.p**, lines 60–65, 4387–4420: mark construction, static/dynamic links, call, entry and return.
- User-supplied **PascalPCode(2).txt**, lines 15–75 and 153–219: P4 registers and mark fields. The original authors' [P4 chapter 10](https://homepages.cwi.nl/~steven/pascal/book/10pcode.html) and [assembler chapter](https://homepages.cwi.nl/~steven/pascal/book/11assembler.html) corroborate this. The separate supplied Pascal-P4.p file could not be retrieved; the P4 observations are from the supplied chapter and these author-hosted references.
- User-supplied **Pascal-P6.p**, lines 3350–3459 and 12013–12025: instruction descriptions and mnemonics (including `mpc`, `cif`, `cvf`, `cpl`, `mdc`). Lines 6786–6795 show a procedure/function parameter being called indirectly. Lines 11494–11499 name thread and lock exceptions; these names alone are not evidence of a complete concurrency runtime.
- User-supplied **USCD-Pascal-Internal-Architecture.txt** (UCSD p-System Internal Architecture, TI 1983), lines 795–805, 1300–1359, 1463–1504, 1597–1701: segment linking/indirection, execution environment and task state.

P8 is a **new semantic format**. The instruction numbers, frame sizes and address arithmetic of P2/P4/P6/UCSD are not interchangeable. Compatibility is through dialect-specific translators, not by accepting unverified historical binaries as P8 code.

### Main architectural decision

**The evaluation stack stays; raw untyped store addresses go.**

P8 combines:

1. a typed operand stack with typed control-flow blocks;
2. explicit storage places, regions, ownership and borrow tokens;
3. a module/type/linking layer;
4. typed continuations and a common event/future runtime;
5. capability-controlled host services.

A compiler is free to translate this into a register machine, SSA or native code. These are implementation strategies, not externally observable P8 semantics.

---

## 2. Architecture at a glance

```text
Pascal / ML / Rust-like / Scheme / DSL / process frontend
                   │
               typed AST
                   │
       type/effect and capture analysis
                   │
      ownership-aware CFG / compiler MIR
                   │
    escape analysis · drop elaboration · async lowering
                   │
               P8 assembler
                   │
            P8 object/module
                   │
     decoder → linker → ownership + stack verifier
                   │
        ┌──────────┴────────────┐
        │       P8-Machine      │
        │ frames · environments │
        │ heap · regions · types│
        │ tasks · futures       │
        │ channels · mailboxes  │
        └──────────┬────────────┘
                   │
         capability-controlled host ABI
                   │
  reference interpreter / AOT / JIT / Wasm backend
```

Compiler analyses decide *when* to insert borrows, whether closures escape, where allocation belongs, how to lower an async source function, and so forth. P8 validates and executes the resulting low-level contracts. Encoding a source-level feature into bytecode is not equivalent to implementing that frontend's inference or proving its type system sound.

---

## 3. The P8 abstract machine

An execution instance contains a module registry, an allocation/region table, a set of running or suspended tasks, VM execution threads, a scheduler, host capability tables, and a typed constant store.

### 3.1 Logical registers

Registers are a conceptual machine interface; their physical realization may be different in an interpreter and a native backend.

| Register | Meaning |
|---|---|
| `PC` | triple (module instance, function, instruction boundary) |
| `SP` | operand-stack height within current frame |
| `MP` | current activation record (historical mark pointer) |
| `EP` | verified maximum operand-stack height for the frame |
| `NP` | logical allocator/arena frontier, if present; never an exposed raw pointer |
| `ENV` | current lexical environment reference |
| `RP` | active region/scope chain |
| `HP` | current typed exception-handler chain |
| `DP` | cleanup/drop-stack cursor |
| `TP` | VM execution-thread descriptor, including thread-local table |
| `TASK` | currently executing logical task descriptor |
| `CAP` | instance authority context, not a mutable ambient address |

`EP` is derived by verification from stack effects, not trusted as a claim in a module. `NP` need not correspond to a single downward-growing heap. The traditional contiguous heap/stack arrangement may be an embedded implementation profile, not a semantic requirement.

### 3.2 Logical address spaces

- Immutable code: instruction boundaries and symbolic function IDs only.
- Immutable constants: scalars, Unicode strings, aggregate constants, regex/command descriptors.
- Instance globals: typed places initialized in a declared order.
- Activation records: parameters, local places, temporary operand values.
- Region arenas: bounded stack/arena-duration storage, explicit lifetime.
- Owned heap: uniquely owned objects and buffers.
- Environment store: stack-scoped or heap-owned captured environments.
- Managed heap: optional reference-counted or tracing-GC objects.
- Coroutine frame store: persistent state of stackless tasks/generators.
- Thread-local and task-local tables: explicitly different.
- Host resources: opaque capability/resource handles, not process addresses.

No code can convert an integer into a valid checked reference. All checked references originate from an allocated object, a live typed place, or a validated host capability.

### 3.3 Frame header

```text
activation {
    caller_frame       : FrameId?
    return_pc          : CodeLocation?
    caller_sp          : index
    caller_ep          : index
    lexical_env        : EnvRef?
    handler_base       : HandlerCursor
    region_base        : RegionCursor
    cleanup_base       : CleanupCursor
    function_descriptor: FuncId
    params_and_locals  : typed logical slots, initialization flags
    operand_stack      : typed values up to EP
}
```

The **dynamic link** is the caller frame. The **static link** is the parent lexical environment. They must not be conflated.

A direct nested call resolves its required parent environment from the target's lexical declaration and caller's environment chain; the verifier checks that the specified depth is valid. An indirect closure call uses the closure's captured environment, not the current caller's static link.

A synchronous frame cannot be arbitrarily captured by an escaping closure. A compiler either captures individual values into an environment that outlives the closure or keeps the closure stack-scoped. The language never preserves a dangling mark pointer.

### 3.4 Call convention

Function descriptors contain parameter and result types, ownership modes, region parameters, effects, lexical parent, environment shape, maximum stack/locals and cleanup metadata.

- `CAL f, depth`: consume precisely the target's ordered arguments; allocate frame and install parent environment. A top-level function uses `depth = none`.
- `RET`: transfer declared result values to caller, run remaining mandatory cleanup and restore caller state. Borrowed results must satisfy declared output regions; local-stack borrows cannot escape.
- `TAL`: tail call only after all frame-owned nontransferred values are cleaned up and no outstanding loan/handler requires the current frame. The new callee replaces the old frame.
- `CAL.NATIVE import`: invoke a typed host ABI binding with capability checks; never jump to an integer address.

`MST; CUP; ENT; RET` can remain familiar assembly *macros* in a legacy reader; new P8 binaries use a single verified call sequence. P8 never depends on a fixed four- or five-word mark.

---

## 4. P8 type system

Types are represented in a canonical type graph. Native layout is computed from a target ABI descriptor; logical P8 values do not expose the machine's pointer width.

### 4.1 Type grammar (design-level)

```ebnf
type      ::= scalar | named | typevar | array | set | tuple | record
            | variant | owned | borrowed | slice | proc | atomic
            | handle | future | generator | mailbox | channel | session
scalar    ::= "unit" | "bool" | "char8" | "rune"
            | "i8" | "i16" | "i32" | "i64" | "u8" | "u16" | "u32" | "u64"
            | "f32" | "f64" | "bytes" | "utf8"
array     ::= "[" type ";" const_nat "]"
set       ::= "set<" ordinal_type "," const_nat ".." const_nat ">"
tuple     ::= "(" [type {"," type}] ")"
record    ::= "record" "{" {field ":" type ";"} "}"
variant   ::= "sum" "{" variant_ctor {"|" variant_ctor} "}"
variant_ctor ::= ident [ "(" type {"," type} ")" ]
owned     ::= "own<" type ">" | "buf<" type ">" | "rc<" type ">"
            | "arc<" type ">" | "gc<" type ">" | "pin<" type ">"
borrowed  ::= "&" region [ "mut" ] type
slice     ::= "slice<" region "," permission "," type ">"
proc      ::= ("fn" | "fnmut" | "fnonce") "<" signature "," region ">"
atomic    ::= "atomic<" scalar ">"
handle    ::= "resource<" resource_id ">" | "cap<" authority_id ">"
future    ::= "future<" type ["," region "," affinity] ">"
generator ::= "generator<" yield_type "," result_type ["," region "," affinity] ">"
mailbox   ::= "actorref<" type ">" | "mailbox<" type ">"
channel   ::= "tx<" type ">" | "rx<" type ">"
session   ::= "endpoint<" protocol ">"
signature ::= "(" [type {"," type}] ")" "->" "(" [type {"," type}] ")"
              ["!" "{" effect {"," effect} "}"]
region    ::= "'static" | "'" ident
```

Generics are a linkage/type-checking feature; the first executable profile uses monomorphization. Later erased generics require explicit type dictionaries, layout operations and verified dispatch; an unconstrained type variable cannot occupy arbitrary bytes.

### 4.2 Value classes and traits

| Trait/class | Meaning |
|---|---|
| Copy | duplication is harmless; implicit copy operations permitted |
| Clone | explicitly declared copy-like operation, possibly allocation/refcount update |
| Move | transfers ownership and invalidates source place |
| Drop | deterministic cleanup of a live initialized value |
| Send | ownership may cross execution-thread/task isolation boundaries |
| Sync | safe synchronized/immutable sharing across threads |
| SuspendSafe | legal to remain live during suspension, in this storage/lifetime context |
| Unpin | value may move after construction without invalidating self-references |
| Serializable | structured wire encoding is defined; not implied by Copy or Send |
| Resource | opaque host or language resource requiring an exactly-once cleanup obligation |

The core type verifier derives structural traits for arrays, records, sums and safe references. Future<T> and Generator<Y,R> are shorthand: concrete descriptors carry capture lifetimes, affinity (local, pinned-worker, or migratable) and structural ownership traits. A future borrowing a stack region cannot escape that region merely because it is a future. User-supplied implementations of unsafe traits are not trusted in a safe module merely because metadata says so. Reference counts use explicit Clone, not ordinary DUP. Unique owners, mutable loans, resource handles, pending futures and pinned owning references are non-Copy.

Copying a shared *loan* is also explicit in P8 (see below). This is a more conservative bytecode convention than Rust's freely copyable shared reference source syntax.

### 4.3 Recursive ADTs

```text
.type List<T> = sum {
    Nil
  | Cons(T, own<List<T>>)
}

.type Tree<T> = sum {
    Leaf(T)
  | Node(own<Tree<T>>, own<Tree<T>>)
}

.type Option<T> = sum { None | Some(T) }
.type Result<T,E> = sum { Ok(T) | Err(E) }
```

Nominal type IDs permit mutually recursive declarations. A layout validator computes strongly connected components of by-value containment. Every recursive cycle must cross an indirection or use an explicitly supported unsized view. Reject `type Bad = record { self: Bad; }`. No infinite inline memory layout is permitted.

The logical representation is discriminator + typed fields. The backend may use niche/tagged-pointer optimizations only if layout, safe projection, pattern matching and destruction all remain observationally equivalent. Binary data records are separate explicit wire layouts; VM pointer layout is not a wire format.

`ADT.NEW`, `ADT.SWITCH`, `ADT.UNPACK` and typed field projections support pattern compilation. Switch edges refine the discriminator in the verifier. A payload cannot be moved out of a variant without a matching proof. Custom destructor types cannot be arbitrarily dismantled outside their authorized destructor.

### 4.4 Scalars and Pascal compatibility

The portable core chooses fixed widths, explicit signedness, explicit integer overflow mode (checked / wrapping / saturating), division semantics (truncate toward zero; zero divisor and signed overflow trap), checked casts, and explicit array/subrange bounds checks.

Floating-point baseline: IEEE binary32 and binary64; nearest-even rounding, canonical NaN for operations, deterministic signed-zero and comparison rules. No implicit contraction or reassociation. Transcendentals belong to a profile/library because cross-platform accuracy and bit reproducibility need separate contracts.

Pascal ordinal types, enums, subranges, packed records, sets, fixed arrays and file abstractions are preserved through type descriptors and host resource interfaces. Traditional Pascal integer size/character encoding is chosen by its frontend/legacy profile, not silently by the host CPU. A rune is a validated Unicode scalar; char8 is a legacy byte character.

---

## 5. Storage, references and ownership

### 5.1 Places versus values

A **place** locates typed storage; a **value** is a typed item on the operand stack. A place denotes an object identity plus a typed subpath (field, array element, dereference), lifetime, generation and permission context.

```text
Place<T> = (storage_id, generation, offset, subpath, lifetime, access)
```

Depth zero denotes the current frame; greater lexical depths select live enclosing environments whose slots the linker and verifier have resolved. An escaping closure uses its explicit capture fields instead of depending on expired enclosing frames. A place is a verifier-visible transient locator, not a duplicable native pointer. It may be used for projection, loading Copy values, moving an initialized field, or creating a loan. It must not be stored in a global, message, closure or ordinary heap object; create a checked reference instead. Dynamic indexing is bounds-checked and conservative for alias analysis.

Simple example:

```p8
.func increment(x: i32) -> i32
.locals { tmp: i32 }
entry []:
    LOD 0,x                 ; copy x
    LDI i32,1
    ADD i32,checked
    STR 0,tmp               ; initialize previously empty place
    TAK 0,tmp               ; move out; Copy is also allowed
    RET
.end
```

`STR` initializes an empty place; `REPL` exchanges a live value and returns its former value so the caller may explicitly drop it. Assignment of a resource can never silently overwrite its cleanup obligation.

### 5.2 Ownership state

The verifier maintains initialization and move flags at the level of field paths, not only entire locals:

```text
Uninitialized | Initialized(T) | Moved
```

A resource transfer changes who is responsible for destruction. The source place becomes Moved; dropping a moved place is rejected, and loading an uninitialized field is rejected. Aggregate destruction visits only initialized live fields in reverse declaration order; scope cleanup also respects the loan dependency graph so borrows are discharged before their owners are destroyed.

`DUP` requires Copy; `DROP T` consumes one value and discharges its cleanup obligation. A compiler inserts cleanups on every normal return, explicit scope exit, early branch, exception and cancellation. The loader independently verifies cleanup tables.

### 5.3 Loans

Let L be a set of live loans. Each loan records root allocation, subpath/range, shared or exclusive permission, lifetime/region, generation, and optional parent loan.

```text
BRS 'r : Place<T>        -> &'r T
BRM 'r : Place<T>        -> &'r mut T
BCLONE : &'r T          -> (&'r T, &'r T)
BEND   : &'r [mut] T    -> ()
```

A shared loan forbids mutation and moves of overlapping storage while it lives. An exclusive loan forbids all competing access except authorized access through that loan. Disjoint fields can be borrowed simultaneously. For dynamic index aliasing, assume overlap unless proven disjoint or use a runtime checked split operation.

The base verifier is conservative: explicit loan births/ends, symbolic region outlives constraints, and no inferred arbitrary pointer aliasing. A frontend can implement Rust-style nonlexical lifetimes by emitting earlier `BEND` instructions. No claim is made that P8 reproduces Rust's complete reference aliasing model.

Reborrowing is explicit:

```text
BREB shared/'r or mut/'r : RefParent<T> -> (SuspendedParent, ChildRef<T>)
BJOIN                    : (SuspendedParent, ChildRef<T>) -> RefParent<T>
```

The parent is inaccessible until the child and all its descendants end. For simplicity, baseline reborrow suspends even a shared parent; a more permissive verifier profile can support simultaneous shared reborrows. `BCLONE` creates another shared loan token; each token must be ended or transferred. Ending the last descendant makes the underlying storage available according to its owner.

Loan values are affine. All copies/children have explicit representation or a statically equivalent verifier proof. The runtime may erase loan metadata in trusted, verified native code only if lifetimes and effects remain equivalent.

Borrowed reads and writes preserve the loan token:

```text
RLOD T : [&T]            -> [&T, T]              requires Copy(T)
RREPL T: [&mut T, Tnew]  -> [&mut T, Told]       requires initialized(T)
BINIT  : [Place<Uninit<T>>] -> [InitRef<T>]       unique initializedness-builder loan
RINIT T: [InitRef<T>, T]  -> [&mut T]             builder-only
```

Returning a loan is legal only where the signature exposes a suitable lifetime tied to an incoming borrow or other valid long-lived owner. Dropping an owner while any overlapping loan survives is forbidden.

### 5.4 Fat pointers, slices and provenance

The P6 instruction catalog already contains complex and fat pointers. P8 makes metadata and lifetime part of the type.

Logical bounded reference:

```text
Ref<T> = { allocation_id, generation, byte_offset,
           byte_extent, permission, lifetime, loan_id }

Slice<T> = { Ref<T>, element_count, stride, element_type }
Dyn<Trait> = { object_ref, verified_witness_table_id }
Closure = { function_id, environment_ref, signature_id, call_kind }
```

A native implementation may physically represent a slice as pointer+length and keep provenance, generation and ownership in verifier metadata/side tables. The logical abstract machine does not require all fields to occupy a fixed number of native words.

`SLICE.MAKE` derives a view from an existing authorized array/buffer loan; limits are computed from the owner layout. `SLICE.SUB` checks `start <= length` and `count <= length-start` before multiplying or adding; it cannot widen a view. `SLICE.GET` checks index, type and permission. A checked mutable split produces disjoint subloan tokens; the original loan is suspended and must be reunited or ended after children are discharged.

Bounds, alignment, initializedness, object generation, element size, permitted access and arithmetic overflow are independently checked in the reference implementation. A zero-length slice is legal; it cannot be dereferenced. A stale allocation ID is rejected and generations are never reused in a way that permits a stale valid handle.

Raw pointers, integer-address conversions, unchecked external memory and pointer arithmetic exist only in the explicitly enabled unsafe/native profile. A safe module cannot fabricate a reference by deserializing bytes. Unsafe/native code is outside the safe verifier's guarantees.

### 5.5 Allocation choices

| Operation | Purpose |
|---|---|
| `REG.ENTER`, `REG.LEAVE` | create/end lifetime-bounded region |
| `ALLOCA T,'r` | reserve typed uninitialized stack/arena storage as a place |
| `BOX T` | move an initialized T into an owned heap object |
| `UNBOX T` | consume owner, move out T, release storage after loan checks |
| `BUF.NEW T` | sized dynamic allocation without exposing uninitialized values |
| `BUF.PUT T` | initialize next builder element (linear sequential initialization) |
| `BUF.SEAL T` | finalizes only if initialized_count = length |
| `BUF.BORROW T` | obtain a checked bounded loan of a sealed buffer; access via SLICE.GET or reborrow |
| `DROP T` | structural/resource destruction, no silent owner overwrite |

The first `BUF` builder profile uses a sequential cursor, not arbitrary initialized indices. R.INDEX can reborrow an element of a slice into a child reference and restore the original bounded token via BJOIN. A later initialized-subrange profile can support sparse builders. Length and byte-size overflow are checked before allocation. The initial BOX, ALLOCA, BUF.NEW and CLNEW instructions have a structural-allocation-trap failure contract, not an unannounced Result. A separately typed fallible allocation interface can return original operands and an allocation error. Construction is all-or-nothing and failure must not leak a host-owned resource.

Stack/region storage may use an actual native stack, a bounded arena, or an embedded fixed pool. Lifetime is semantic. `REG.LEAVE` requires no surviving borrowed reference or untransferred allocation from that region; live resources in region storage must have been dropped.

Optional `Rc`, `Arc`, and `Gc` are distinct managed ownership policies. Rc is non-Send unless a verified transfer policy exists; Arc requires thread-safe content. Use weak references or tracing collection for cycles; deterministic resource disposal must not rely on arbitrary GC finalizer timing. GC tracing edges come from validated type descriptors and safepoint root maps.

### 5.6 Resource-owning types

```text
.resource File {
  affinity = any_thread
  transfer = move
  drop     = @fs.close_nothrow
}
.type Log = record { handle: resource<File>; pending: buf<u8>; }
```

Destruction is a language-level contract. Resource destructors in safe core are nonthrowing and nonsuspending, may not resurrect moved values, and have a declared bounded cleanup effect. A fallible flush is an ordinary explicit operation returning Result, not a hidden async destructor. For a lock guard the destructor unlocks; for a process handle the configured policy closes the handle (automatic process termination is not assumed). The owner of a resource determines when it is closed.

A hard process crash, forced host termination or physical power failure cannot guarantee execution of user destructors. Structural traps terminate the affected instance/task safely and revoke its host handles according to the host policy. Ordinary exceptions and cooperative cancellation do run verified cleanup.

---

## 6. Higher-order P-code: closures, upvalues and environments

P4's lexical static link works as long as its linked frame is alive. P8 preserves lexical addressing but packages an executable function with an environment when a first-class function value is needed.

### 6.1 Closure environments

```text
.env AdderEnv { by_value n: i32 }
.func adder_body(env: AdderEnv; x: i32) -> i32
entry []:
    UPLOD n
    LOD 0,x
    ADD i32,checked
    RET
.end

.func make_adder(n:i32) -> fn<(i32)->(i32),'static>
entry []:
    LOD 0,n
    CLNEW.HEAP AdderEnv,adder_body,fn
    RET
.end
```

The k captured values already on the stack are consumed by `CLNEW` in declared field order. The environment is initialized atomically; on structural allocation failure no closure becomes visible; discharge/revoke the captured resources under the trap policy. A fallible variant would return captures explicitly and has a different signature. A closure's descriptor identifies both the function signature and environment type; calls cannot reinterpret fields as a different type.

Capture modes: Copy, Move, shared borrow, exclusive borrow, or checked managed cell. A stack-created closure can be cheaper but never escapes its region. Heap allocation does not magically extend the lifetime of a borrowed stack local. An escaping closure captures copies/moves, or references valid for the closure's declared region. Capture a newly allocated shared cell if multiple closures must observe changing upvalues.

`UPLOD` copies a captured field, `UPTAK` moves a field (FnOnce or permitted ownership context), `UPLDA` produces a capture place, `UPSTR` initializes an empty authorized field. `UPREPL` exchanges a live field. A read-only closure cannot arbitrarily replace an environment field.

### 6.2 Calls

- `CALC.S sig`: take a shared loan of a Fn closure followed by ordered arguments; return the loan and results.
- `CALC.M sig`: take an exclusive loan of a FnMut or Fn closure; return the loan and results.
- `CALC.O sig`: consume a closure of kind FnOnce (or any owned compatible closure), transfer its captures and run normal cleanup.

These conventions keep ownership explicit. Exceptional edges either preserve retained receiver/argument loans in a verifier-declared handler slot or discharge them during unwind; no loan obligation is silently lost. User-level syntax may automatically create/end loans around calls.

### 6.3 Mutable upvalues

A compiler that sees two closures capture the same mutable variable can lift the variable into an owning cell *before* producing either closure. `CELL.NEW` yields a local Rc-like shared cell; explicit clone operations duplicate ownership. Checked cell access either uses exclusive access or returns a typed dynamic borrow error. Cross-thread mutable capture requires an Arc-backed mutex/actor-owned state, not an unsynchronized cell. This is equivalent to conventional upvalue lifetimes without retaining entire vanished activation records.

The compiler need not choose the most conservative heap allocation in every case. Escape analysis and interprocedural specialization may eliminate allocations or represent a proven nonescaping environment as an inline frame layout.

---

## 7. Control flow and verification

### 7.1 Typed blocks

The assembly model is a graph of functions, not a flat arbitrary-address instruction stream.

```text
.block entry []
.block loop [i32, i32]
.block exit [i32]
```

Every block declares the operand-stack types arriving at its first instruction. Branch instructions transfer exactly these values, in order. With a fixed stack object model, this recovers many advantages of SSA block parameters while retaining a stack interpreter. Conditional branch consumes its bool and transfers the remaining stack to the chosen target. Unreachable code remains structurally decoded and typed; it cannot be an arbitrary entry point.

The verifier state at an instruction is:

```text
V = (S, Γ, I, L, R, D, H, E)
S = operand-stack types and ownership tokens
Γ = local/global/capture types
I = initialization / moved-state map
L = outstanding loan graph and overlap constraints
R = region stack and outlives constraints
D = cleanup obligations
H = handler context
E = permitted effects / capabilities
```

Transfer judgment:

```text
Γ ; E ⊢ instruction : (S,I,L,R,D,H) → (S',I',L',R',D',H')
```

Example rule (simplified notation):

```text
Γ(p)=T       initialized(p)       no_conflict(L,p,exclusive)
r ≤ lifetime(p)                   loan ℓ fresh
—————————————————————————————————————————————————————————
 BRM r : [Place<T,p>]·S ; L → [&mut^ℓ_r T]·S ; L ∪ {ℓ}
```

Merge rules are intentionally conservative. Stack height/types must agree, including affine resources. Region/handler nesting must agree. Any initializedness/loan fact needed after the merge must hold on all predecessors. The initial core (and ownership profile when enabled) rejects mismatched live loans or drop obligations at a join; the compiler can split edges and end loans/drop values to normalize states. Owner identities may be symbolic block-parameter tokens rather than concrete allocation IDs. A later analysis profile can accept richer joins proven sound.

Paths that can throw validate the handler's declared stack and cleanup state. Returns require no live region/loan/resource that is neither transferred nor discharged. A program cannot branch into another function, the middle of an instruction, or an incompatible drop or suspension state.

### 7.2 Errors and effects

Recommended effect labels: `alloc`, `drop`, `mut`, `throw<E>`, `io<cap>`, `spawn`, `await`, `atomic`, `clock`, `exec`, `ffi`, `unsafe`. A pure function cannot call an impure binding without declaring the corresponding effect. An effect declaration is not authority: the host must also grant the required capability.

Three classes of failure:

1. validation error: before execution, reject malformed or ownership-invalid modules;
2. language error / Result / typed exception: handled by program and runs cleanup;
3. structural trap: bad bounds, arithmetic failure (when checked), exhausted machine quota, invalid capability or violation; cannot be caught in safe P8 core unless explicitly designated as recoverable by a typed library wrapper.

Exception support is not novel relative to P6. The improvement is explicit typed handlers and ownership-aware unwinding. `TRY`, `ENDTRY`, `RAISE E` and handler metadata describe valid edges; handler entry receives E. `DEFER` registers a nonthrowing nonsuspending FnOnce cleanup. All scopes exited during unwind discharge their loans and drop flags as laid out by verification.

### 7.3 Illustrative operational transitions

Let σ = (module table, allocation table A, loan ledger L, thread T, task Q, stack S, region R, cleanup D, scheduler K, host handle table C). An interpreter step is a partial relation σ —instruction/event→ σ′. The verifier rejects illegal static steps; dynamic checked failures use their specified failure class. For example (S·v denotes a push):

```text
LOAD.COPY:
  A[p] = Initialized(v:T), Copy(T), readable(p,L)
  (S·Place(p), A, L) → (S·v, A, L)

TAKE:
  A[p] = Initialized(v:T), movable(p,L)
  (S·Place(p), A, L) → (S·v, A[p := Moved], L)

BORROW.MUT:
  A[p] live and initialized, valid_region(r,p), no_overlap(L,p)
  (S·Place(p), A, L) → (S·Ref(p,ℓ,r,mut), A, L ∪ {ℓ})

END_LOAN:
  ℓ live, no children, token consumed
  (S·Ref(ℓ), L) → (S, L − {ℓ})

RLOD:
  ℓ live, authorized p, Copy(T), A[p] = Initialized(v:T)
  (S·Ref(ℓ), A, L) → (S·Ref(ℓ)·v, A, L)

SEND_COMMIT (linearization):
  PendingSend owns m, receiver offer enabled or buffer has space
  (PendingSend(m), channel queue q, owner(m)=operation)
    → (Committed, enqueue-or-deliver(q,m), owner(m)=channel-or-receiver)

AWAIT_PENDING:
  Future poll = Pending(registration), persistent frame F valid
  (running Q, S=[future], F) → (waiting Q, S=[], F[pending=future,state=s])

AWAIT_READY:
  Poll = Ready(v), pending slot consumed, state=ready
  (running/resumed Q,F) → (Q.pc=ready_block, S=[v], F[pending=empty])
```

These rules omit allocator, cleanup and scheduler details for readability. They identify the ownership change and stack transition that the reference interpreter and verifier must implement. The send transition is atomic with respect to cancellation/other select offers; the await transition must use generation-checked wake registration and cannot retain transient native stack frames.

### 7.4 Soundness goals (not proved here)

A future mechanized specification should establish:

- no access to uninitialized or freed storage in verified safe execution;
- preservation of stack/block types;
- uniqueness of each live unique ownership token;
- exclusive-loan and shared-loan noninterference;
- no dangling local/TLS references after region/thread lifetime ends;
- exactly-once normal/cancellation cleanup for live resources;
- no double commit of a communication offer;
- absence of data races in the defined safe shared-memory profile;
- equivalence of interpreter and optimizing lowering for observable effects.

These require a complete formal semantics and proof or equivalent independent verification, not just tests. There is no general claim of deadlock freedom, termination, freedom from all side channels or formal equivalence to Rust.

---

## 8. Model of concurrency: one machine, three programming models

Do **not** make CSP, pi-calculus and actors three mutually incompatible virtual machines. Implement one common scheduler, mobile capabilities, typed futures and message transfer, and let frontend profiles express different communication disciplines.

```text
logical process/task
 ├─ (stackless) future/coroutine continuation
 ├─ (optional) stackful legacy task
 ├─ actor-owned state / inbox
 ├─ task-local storage
 ├─ nursery / supervisor membership
 └─ own resources, pending operations and cancellation state
```

A VM execution thread may execute multiple logical tasks. Work-stealing, single-thread event loops and real-time fixed-priority schedulers are implementations/profiles. The reference baseline uses a single event loop with deterministic selection under a specified scheduler policy; native parallel workers are an extension.

### 8.1 Task control block (UCSD TIB generalized)

```text
Task {
  id, generation, state: Created | Runnable | Running | Waiting
                         | Cancelling | Completed | Failed | Cancelled,
  kind: stackless | stackful,
  control: CoroutineFrame | StackContext,
  scheduling: priority, affinity, ready_sequence, budget,
  wait: operation_id / registration_generation,
  nursery_id, cancellation_token,
  task_local_table, capability_context,
  completion_result, cleanup_state
}
```

A stackful task contains its own PC, SP, MP, EP, lexical environment and cleanup/handler context (as in the UCSD task approach). P8 does not need a stackful implementation for normal async tasks; they persist only their coroutine frames.

`NURS.ENTER` opens a structured-concurrency nursery. `TASK.SPAWN` adds a future to it and returns a join handle; `TASK.JOIN` creates a future of the task outcome. `TASK.CANCEL` requests cancellation, not instantaneous killing. `NURS.EXIT` returns a future which resolves after children finish (or the configured cancel-siblings-on-error policy has drained them). NURS.ENTER yields an owned Nursery token; TASK.SPAWN takes it and a future and returns it alongside Join<T>; NURS.EXIT consumes it. Baseline children own their state or hold static references. A later scoped-borrow profile may prove a child cannot outlive a nursery containing borrowed state. Detached tasks require explicit host authority and wholly owned/static captures.

A budgeted interpreter reaches safepoints at verified branches/calls and supported long operations; a blocking host function is not silently allowed on an event-loop worker. A scheduler may preempt at safepoints, but cannot tear an in-progress ownership-transfer transaction.

### 8.2 CSP profile: communication and guarded choice

```text
CHAN.NEW<T>(capacity: u32) -> (Tx<T>, Rx<T>)
capacity = 0: rendezvous (no buffered messages)
capacity > 0: bounded FIFO
```

Default Rx is unique; Tx can be cloned explicitly under a declared MPSC profile. A channel owns messages after a successful send; receiver obtains that ownership. Payload type T must satisfy the appropriate cross-task transfer rules. A send moves—not clones—its message. Cross-thread Send rules apply even if a particular execution happens to be single-threaded, unless a distinct local endpoint type is used.

Stable baseline call contracts:

```text
CHAN.TRY_SEND : (Tx<T>, T) -> (Tx<T>, Result<unit, SendError<T>>)
CHAN.TRY_RECV : Rx<T> -> (Rx<T>, RecvStatus<T>)
CHAN.SEND     : (Tx<T>, T) -> Future<(Tx<T>, Result<unit, SendError<T>>)>
CHAN.RECV     : Rx<T> -> Future<(Rx<T>, Option<T>)>
```

SendError retains the unsent value (full/closed/cancelled-before-commit). RecvStatus distinguishes item, empty and closed. Async receive returns None only after the send side is closed and queued values have been drained. Dropping the last endpoint closes that direction according to channel semantics.

**Ownership transaction:** before commit, the operation owns the sender/receiver endpoint and pending message. At the single commit point, the channel/receiver owns the message. Failure before commit returns the original payload, or drops it if the entire operation is itself abandoned. Cancellation after commit must not create another copy or claim that the message was never sent. A dropped future still cleans up its own remaining resources.

Guarded select is not just polling several send futures (which might all commit). Build linear offers:

```text
OFFER.SEND / OFFER.RECV / OFFER.TIMER
SELECT.NEW layout  -> SelectSet<Choice>
SELECT.AWAIT       -> Future<Choice>
```

Select performs atomic registration and chooses at most one enabled offer. It returns the winning result *and the losing offers' original endpoints/payloads* as a typed Choice record. Any operation explicitly discarded is subjected to its cleanup contract. A single event-loop implementation can linearize commit in queue order; a parallel runtime needs an atomic winner record and registration cancellation with generation checks.

Deterministic policy: choose the oldest enabled registered offer, ties in descriptor order. Other policies (rotating selection, priority) are explicit; no general fairness, progress or absence of deadlock is promised. CSP traces and refusals may be analyzed by a frontend or proof extension.

### 8.3 Pi-calculus profile: mobile channel names

A channel endpoint is a first-class unforgeable capability, so it can itself be the payload of another channel.

```text
ν x.P            allocate fresh channel pair; keep endpoints private
P | Q            spawn two computations in a nursery
x!y.P            move/clone allowed name y into send on x; then continuation P
x?(y).Q          receive fresh capability y; then continuation Q
!P               server loop/replication under resource and scheduling bounds
```

A synchronous pi-calculus encoding uses rendezvous channels; asynchronous variants use buffer semantics. A fresh name is an allocation identity with generation and access rights, not a publicly guessable numeric address or cryptographic principal. Private-name extrusion is normal checked capability transfer.

Example:

```text
let (outbox_tx, outbox_rx) = newchan<Tx<Reply>>(0)
let (reply_tx, reply_rx)   = newchan<Reply>(1)

spawn producer(outbox_tx, reply_tx)  // moves ownership
let (outbox_rx, transferred_tx) = await recv(outbox_rx)
await send(transferred_tx, Reply.Ok(...))
```

A separate optional session-type profile uses protocols:

```ebnf
protocol ::= End | "!" type "." protocol | "?" type "." protocol
           | "+" "{" label ":" protocol {"," label ":" protocol} "}"
           | "&" "{" label ":" protocol {"," label ":" protocol} "}"
           | "mu" ident "." protocol | ident
```

Pair only dual protocols; endpoint operations consume one linear endpoint and return its successor protocol state. On failure before communication commit, either return the old endpoint plus error or terminate the session under a declared abort contract. No silent protocol advancement. Session-local duality and linearity are practical checks; global protocol progress or bisimulation equivalence requires further analysis. This is a concrete execution encoding inspired by pi-calculus, not a claim that arbitrary pi processes are already bisimilar under every scheduler and buffer policy.

### 8.4 Actor profile: isolation and mailbox

An actor owns mutable state and a receiver mailbox; other actors receive only an ActorRef<M> or transferable immutable/synchronized values. ActorRef is clonable and capability-bearing, never exposes another actor's memory.

```text
.type Message = sum {
  Add(i64)
  Get(Tx<i64>)
  Stop
}
.actor Counter {
  state: i64
  mailbox: Message
  behavior(state, message) -> next_state | stop
}
```

`ACTOR.SPAWN` consumes isolated initial state and behavior, creates a bounded mailbox and ActorRef. `ACTOR.TRY_TELL` commits one send or returns the message. `ACTOR.TELL` creates an async backpressure operation; it has the same before/after commit ownership rules as channels.

Mailbox semantics: ordered per sender/recipient pair for committed messages; no global ordering across concurrent senders. A baseline actor handles one message at a time; it does not reenter its handler while a handler is suspended. Handler output may choose a new behavior (become), send messages or terminate. Selective receive is optional: scan only up to the configured per-turn budget, retain unmatched messages, resume later; never silently drop them. ACTOR.BECOME is a terminal message-turn transition: the new behavior/state is installed and the old nontransferred state is dropped. Supervision policies (restart, stop, escalate), dead-letter handling and ask/reply are runtime libraries over the explicit primitives. Ask is a request message containing a one-shot reply endpoint, not a hidden RPC opcode.

CSP and pi-calculus channels can also be used inside actors. This is useful interoperation rather than a violation of the actor abstraction, provided private state is not leaked as a mutable reference.

---

## 9. Stackless coroutines, futures and async/await

### 9.1 Coroutine frames

An async function is not an ordinary call which saves its entire native call stack. The compiler lowers it to a resumable state machine with a typed persistent frame:

```text
frame AsyncRead {
    state       : u32,
    flags       : per-field initialization/drop bits,
    socket      : resource<Socket>,
    pending_read: Future<Result<Bytes, IOError>>?,
    saved_locals: ...
    failure     : optional typed error,
    cleanup     : table identified by state
}
```

The async constructor captures inputs and returns an inert owned Future<T>. A poll attempts progress and returns Pending or Ready(T). On Pending, execution does not retain arbitrary nested synchronous frames. It registers a waker and returns to the scheduler. Wakeups are hints to re-poll; after an operation is Ready, consume the result once. A generation prevents stale notifications from reviving a completed/reused task.

`AWAIT slot,ready,state` is a terminator. At this boundary the transient operand stack contains exactly one Future<T>; other live values have already been spilled into typed frame fields. The instruction takes ownership of that future. If Ready, push T as the sole block argument at ready; if Pending, save it in slot, set state and release the synchronous frame. The resume table maps state to the pending poll and ready continuation. Resumption never jumps into a stale native stack.

```p8
.async read_then_size(s: resource<Socket>) -> Result<u64, IOError>
.frame { s: resource<Socket>;
         pending: future<Result<(resource<Socket>,bytes),IOError>> }
.states { resume_read: (pending, ready) }
entry []:
    FRAME.TAK s
    CAL.NATIVE socket_read_owned        ; Future<Result<(Socket,bytes),Error>>
    AWAIT pending,ready,resume_read      ; block on future; no stale stack
ready [Result<(resource<Socket>,bytes),IOError>]:
    ADT.SWITCH { Ok: got; Err: failed }
got [Result#Ok]:
    ADT.UNPACK Result,Ok               ; [Socket,bytes]
    SWAP
    DROP resource<Socket>              ; socket now explicitly closed
    CAL bytes_length,none              ; bytes moved/consumed; yields u64
    ADT.NEW Result<u64,IOError>,Ok
    A.RET
failed [Result#Err]:
    ADT.UNPACK Result,Err
    ADT.NEW Result<u64,IOError>,Err
    A.RET
.end
```

This snippet is illustrative typed assembly. The pending field matches the imported socket_read_owned signature (Future<Result<(Socket,bytes),IOError>>); the verifier rejects any inconsistency. The host import owns the socket while in progress; the Err arm must specify its disposition and close it if not returned. Successful socket and bytes ownership are transferred to the Ok result.

A synchronous caller creates the future and may schedule/join it; synchronous calls cannot suspend implicitly. Source-language `async` functions are converted to async constructors plus resumable bodies.

### 9.2 Suspension safety

Core rule: no transient place, native stack borrow, thread-local borrow, active exclusive parent-loan suspension token, or unsuspendable resource across a suspension point. For an async frame declared movable between workers, all persisted fields must be Send and SuspendSafe.

A conservative first version rejects borrowed values crossing suspension except static shared immutable references. A later pinned-frame profile can allow loans into owned, stable coroutine-frame storage if it proves the frame is pinned, referents outlive the loan, cancellation cleanup is correct, no competing ownership escape exists, and thread migration is permitted by its traits. Pinning alone does not make an arbitrary reference safe.

`LockGuard` is !SuspendSafe by default: holding a blocking mutex while an async task sleeps can deadlock the event loop. An explicitly asynchronous lock profile may allow an async mutex guard with its own cancellation and scheduling semantics.

### 9.3 Generators

Generators use the same persistent frame concept but a different result protocol:

```text
Step<Y,R> = Yield(Y) | Done(R)
GEN.NEW / GEN.NEXT / GEN.YIELD / GEN.RET
```

Yield transfers ownership of Y and saves a state; Next resumes the generator exclusively. A completed generator must not execute again. Async generators are a composition with futures (streams), not a mechanism that exposes ordinary stack addresses.

### 9.4 Cancellation and events

Cancellation is cooperative and observed at safepoints/await. An async operation is cancellable only according to its specific contract. Before communication commit a cancelled send may return its payload; after commit it cannot roll it back. A cancellation handler drops initialized frame fields, deregisters pending operations, closes resources and resolves Join with Cancelled. Operations that may complete after cancellation retain or dispose of host-owned resources safely, including delayed readiness notifications.

The event loop contains runnable queues, monotonic timer/deadline heap, waiter registry, host I/O readiness/completion adapters and cancellation queue. Linux epoll/io_uring, BSD kqueue, Windows IOCP, embedded polling and simulated replay are possible adapters. The bytecode depends only on typed registration/completion contracts, not kernel syscall numbers.

No host event registration may lose a wake between observing Pending and registering a wakeup. Register+recheck under the same synchronization discipline, or use an atomic state transition. A wake is idempotent and only makes a runnable task eligible; it does not execute user code recursively on a foreign I/O thread.

---

## 10. Thread-local storage and shared memory

### 10.1 TLS versus task-local storage

This is essential when async tasks migrate.

```text
.tls worker_cache : Cache = initializer()
.tasklocal request_id : u64 = 0
.global shared_counter : atomic<i64> = 0
```

`TLS.LDA symbol` resolves the current **VM execution thread's** slot. `TASK.LDA symbol` resolves the current **logical task's** slot. A scheduler may bind VM threads to actual OS threads; if it uses an implementation-managed virtual thread, the mapping is specified in the profile. A suspended task may resume on a different worker and therefore observe different TLS, while task-local state stays with the task.

TLS initialization occurs once per thread per module instance, with cycle/failure handling defined in the loader. TLS values drop at thread shutdown after that thread's tasks are safely detached/drained. Task locals drop with task completion/cancellation. TLS references are thread-affine, !Send and may not cross a migration point; task locals are owner-affine and can remain as *values* across suspension if their storage and types are valid.

### 10.2 Shared-memory contract

- Task isolation by default. An owned mutable region is never accessible by two competing tasks.
- Cross-thread shared values require Sync and explicit structural authorization. Shared mutable state requires an atomic or validated lock/cell abstraction.
- Core parallel profile uses sequentially consistent atomics on a fixed set of scalar widths (emulation with a lock permitted). No torn accesses; atomic objects never mix unsynchronized non-atomic accesses.
- Optional memory-order profile adds acquire/release/acq_rel/relaxed under its explicitly defined happens-before model and tests; invalid CAS failure orders are rejected. No undocumented memory-order lowering.
- `AT.CAS` returns both success and observed value. `AT.RMW` specifies operator/overflow policy. Locks have move-only guards and deterministic unlock cleanup. MUTEX.NEW yields an owning, explicitly clonable MutexLease<T>; LOCK moves that lease into a future and on success produces an exclusive Guard<T>. UNLOCK consumes the guard and returns the lease; dropping the guard unlocks and discharges its lease.
- Operations transferring channels/mailboxes establish publication/consumption happens-before relationships; enqueue/receive cannot leak a partially initialized object.

A safe program is data-race-free under these rules. It may still deadlock or have higher-level logical races. Native FFI and unsafe code require separate reasoning.

---

## 11. Literal DSLs without embedding their languages into the core machine

### 11.1 Regex literals

Source frontend example (illustrative Pascal-P8 syntax, not a prescribed Pascal grammar):

```pascal
const pattern = rx"^[[:alpha:]_][[:alnum:]_]*$";
```

Compiler parses and validates regex at build time into a canonical Regex descriptor in the constant pool. The baseline regex profile uses bounded regular-language automata (Thompson NFA / capped DFA), versioned syntax and Unicode tables, explicit byte-versus-Unicode-scalar mode, capture ordering and matching policy. No backreferences or unrestricted lookaround in the baseline. Memory, input length and work limits are explicit. Linear-in-input matching claims are for a fixed accepted pattern and supported engine, not arbitrary extensions.

The VM only needs operations like:

```text
RX.COMPILE : (Utf8, RegexFlags) -> Result<Regex, RegexError>
RX.ISMATCH : (Regex, Utf8) -> (Regex, Utf8, bool)
RX.FIND    : (Regex, Utf8) -> (Regex, Utf8, Option<MatchRanges>)
```

For dynamic patterns, validate before use under the same budgets. Match ranges are owned offsets into the separately returned original input, not dangling borrows. A view operation can borrow the input under the ordinary slice rules. Regex search, split, replace, streaming match are library or profile operations.

### 11.2 Shell literals

**A shell literal is a typed command plan, not an implicit shell invocation.**

```pascal
const inspect = cmd{ program "wc"; args "-l", $filename; };
let result = await run(proc_cap, inspect.bind(filename));
```

The constant contains structured program ID/path, typed argument slots, pipe graph, environment/cwd policy and optional redirections. String interpolation becomes one argv element, never syntax. A separate raw-shell literal profile, e.g. `sh{...}`, compiles a named POSIX shell script *only as trusted text* with explicit authorization for a shell process; dynamic data goes through positional arguments/environment rather than source concatenation. No automatic glob expansion, command substitution or shell evaluation by an innocent constant load.

OS process execution is a host service with a ProcessCap; file redirection needs appropriate file authority, network access needs the applicable host policy, pipes and child handles are resources. Structured command plans still require platform-specific argument conventions and allowed executables. A command capability is not an OS sandbox and does not by itself constrain everything a permitted child executable might do.

```text
CMD.BIND    : plan + typed arguments -> Command
PROC.SPAWN  : ProcessCap, Command -> (ProcessCap, Result<Process,ProcError>)
PROC.WAIT   : Process -> Future<(Process, ExitStatus)>
PROC.PIPE   : Process -> (Process, Result<Pipe,...>)
```

A process handle owns the wait/close capability, not necessarily the child process's lifetime. Kill/terminate/detach are explicit authorized operations. The async runtime drains or exposes stdout/stderr separately to avoid pipe deadlock. Regex and shell are example *literal plugin* namespaces; JSON, SQL plans, parser grammars, GPU kernels or query expressions can use the same descriptor architecture with their own validation and authority contracts.

---

## 12. P8 object and codefile format

Taking UCSD's segment dictionary as architectural inspiration, P8 is modular, relocatable and linkable without exposing raw host pointers.

Proposed suffixes:

- `.p8a`: readable text assembly
- `.p8o`: relocatable module object
- `.p8`: linked portable module/package
- `.p8lib`: deterministic library archive of modules

Canonical binary format draft:

```text
Header {
    magic = "P8BC"
    major:u16le = 0
    minor:u16le = 1
    required_features:u64le
    optional_features:u64le
    section_count:u32le
    directory_offset:u64le
}

SectionDirectoryEntry {
    id:u32le, flags:u32le,
    offset:u64le, byte_length:u64le,
    count:u64le
}
```

Directory entries ordered by ID; payloads are byte-oriented and nonoverlapping. Checked offsets/lengths and count*element_size calculation; no trust in host alignment, endian or pointer width. Reject duplicate singleton sections, truncated records and overlong/noncanonical LEB encodings. Type/function/block/constant IDs use bounded canonical ULEB128. Signed immediates use SLEB128; fixed numeric constants use explicit little-endian widths. Floating constants have canonical binary representation. Branches reference validated block IDs, not arbitrary byte offsets.

| Section | Contents |
|---|---|
| MANIFEST | name, semantic version, required/optional profile bits, quotas and ABI |
| TYPS | nominal type graph, layout constraints, traits, region parameters |
| SIGS | function signatures, ownership/effects and lifetime constraints |
| CNST | scalars, immutable aggregates, Regex, Command and plugin descriptors |
| FUNC | routine IDs, code extent, max stack, lexical parent and environment type |
| BLKS | blocks and declared entry stack signatures; normal and exceptional edges |
| CODE | opcode stream and typed immediates |
| DATA | typed immutable/mutable global initializers and relocatable handles |
| TLS | thread-local and task-local declarations, init/drop routines |
| ENVS | capture shapes and closure construction constraints |
| ADTS | discriminator/field descriptions; may be merged into TYPS |
| REGN | region parameters and scope/loan metadata (not authoritative proof) |
| DROP | cleanup/drop layouts, field flags and state-specific cancellation tables |
| CORO | frame descriptors, resume state and await/pending slot table |
| IMPORT | module symbol or host capability binding, exact signature/effect hash |
| EXPORT | names, kinds, public typed signatures |
| RELOC | symbolic index remapping for relocatable objects, never native address patching in safe code |
| ROOT | optional/required root map at relevant safepoints; verify against types |
| DBG | source spans, local names, scopes, stack traces; nonsemantic |
| META | provenance/build identity, optional analysis hints or independently checked proof certificates |

Optional sections may be ignored only when not required for execution semantics or verification. Unknown opcode/profile required by code is rejected. A valid hash does not authenticate origin; authenticated signatures and trust policy are a separate package deployment layer.

UCSD's environment vector maps local segment numbers to actual segments. P8 uses a verified module import-index table similarly. A module descriptor and constant/type data can remain resident while cold function bodies are lazily loaded, but no invocation is possible before that body's verified code identity is available. Link/unload must respect active frames, coroutine states, closures and witnesses pointing into the module.

---

## 13. Instruction architecture

The companion **Pascal-P8-ISA.yaml** proposes 183 machine-readable mnemonic entries, feature gates, operand schemas, symbolic stack effects and draft opcode allocation. It is a design input for a generator and verifier, not a frozen implemented binary ABI.

Stack effects are written bottom-to-top. `[a,b] -> [c]` means b is topmost and arbitrary unaffected lower stack contents remain, except terminal instructions and suspension points requiring an exact stack. Types/regions/permissions are symbolic parameters from metadata, not host addresses. A verifier resolves them from the module.

### Core families

| Family | Representative mnemonics |
|---|---|
| Operand stack / constants | NOP, LDC, LDI, DUP, SWAP, ROT, POP, DROP |
| Lexical locals / globals | LOD, STR, TAK, REPL, LDA, GLOD, GSTR, GLDA |
| Checked places / references | P.FIELD, P.INDEX, P.LOD, P.TAK, P.STR, P.REPL, BRS, BRM, BCLONE, BEND, BREB, BJOIN, RLOD, RREPL |
| Arithmetic / sets | ADD, SUB, MUL, DIV, REM, NEG, CMP, CONV, CHK, S.UNION, S.INTERSECT |
| Records / sums | REC.NEW, REC.UNPACK, ADT.NEW, ADT.TAG, ADT.SWITCH, ADT.UNPACK |
| Branch / calls | UJP, FJP, XJP, CAL, CALC.S, CALC.M, CALC.O, TAL, RET, CAL.NATIVE |
| Region / allocation | REG.ENTER, REG.LEAVE, ALLOCA, BOX, UNBOX, BUF.NEW, BUF.PUT, BUF.SEAL |
| Closures / captured environment | CLNEW.STACK, CLNEW.HEAP, UPLOD, UPLDA, UPTAK, UPSTR, UPREPL |
| Lifetime/effects | TRY, ENDTRY, RAISE, DEFER, SAFEPOINT, TRAP |
| Slices / owned views | SLICE.MAKE, SLICE.SUB, SLICE.LEN, SLICE.GET, SLICE.SPLITMUT, SLICE.JOIN |
| Coroutines | A.NEW, FRAME.LOD, FRAME.TAK, FRAME.STR, AWAIT, A.RET, GEN.NEW, GEN.NEXT, GEN.YIELD, GEN.RET |
| Tasks / events | NURS.ENTER, NURS.EXIT, TASK.SPAWN, TASK.JOIN, TASK.CANCEL, TIMER.NEW, EVENT.WAIT |
| Channels / mobile names | CHAN.NEW, CHAN.CLONE_TX, CHAN.SEND, CHAN.RECV, CHAN.TRY_SEND, CHAN.TRY_RECV, OFFER.SEND, OFFER.RECV, SELECT.NEW, SELECT.AWAIT |
| Actors / sessions | ACTOR.SPAWN, ACTOR.TELL, ACTOR.TRY_TELL, ACTOR.SELF, SESSION.NEW, SESSION.ADVANCE |
| TLS / synchronization | TLS.LDA, TASK.LDA, AT.LOAD, AT.STORE, AT.CAS, AT.RMW, FENCE, MUTEX.NEW, LOCK, UNLOCK |
| Literal/host extensions | RX.*, CMD.BIND, PROC.* via profile/imports |

Draft encoding: one u8 primary opcode, followed by each instruction's operands according to its schema. Reserve opcode 0xF0 for an extension prefix followed by an unsigned namespace and operation ID; unknown required extension is a load-time error. Reserved bytes are never interpreted as NOP. The proposed table separates typed operations from the legacy dialect's numerical opcodes.

For portability, advanced operations reference declared type/signature descriptors. A mature instruction catalogue should be spec-generated, with decoder, verifier transfer rules, reference executor and test-vector generators sharing one versioned definition. Semantics must not be reduced to just a list of mnemonic strings.

---

## 14. Source-level sketches

P8 is not a mandated source syntax, but a Pascal-family frontend might expose:

```pascal
type
  List<T> = sum
    Nil;
    Cons(head: T; tail: own<List<T>>);
  end;

function MakeAdder(n: Integer): function(x: Integer): Integer;
begin
  Result := function(x: Integer): Integer
  begin
    Result := n + x
  end
end;

procedure SwapValues(var a, b: borrow mut Integer);
var t: Integer;
begin
  t := a^;
  a^ := b^;
  b^ := t
end;

async function ReceiveLine(c: channel<String>): String;
begin
  Result := await c.Receive()
end;
```

The Pascal frontend must select a concrete source syntax, ownership inference and typed library interfaces. A var parameter may lower to an exclusive loan where statically safe; legacy aliasing behavior is not silently given Rust guarantees. Higher-order ML source may use eager closure conversion, a Scheme frontend may use GC cells, and a systems-language frontend may prefer unique ownership/borrows.

---

## 15. Compiler, runtime and tooling architecture

Recommended components (names illustrative, suitable for a Libstone subsystem):

```text
novostone/P8/
  spec/                 formal grammar, opcode/type/effect/ABI definitions
  asm/                  P8 text assembler and disassembler
  object/               bounded parser, serializer, relocatable modules
  linker/               symbol/type resolution and module loading
  verify/               stack, CFG, move, loan, region, effect validation
  vm/                   reference interpreter and allocation/borrow tables
  runtime/
    environment/        closure/upvalue materialization
    ownership/          drop flags, resources, pinned frames
    task/               nursery, scheduler, task control blocks
    async/              future/continuation/waker/cancellation
    channel/            rendezvous/bounded queues/select
    actor/              typed mailboxes/behavior/supervision
    session/            endpoint protocols
    tls/                OS-thread / logical-task storage
    event/              host event adapters
  stdlib/               portable facilities and typed host service profiles
  legacy/               separate P2, P4, P6, UCSD dialect readers
  targets/              interpreter, C++, native/SSA, optional Wasm
  sdk/                  C ABI and C++ embedding/provider APIs
  tests/                conformance, differential, malformed input, fuzz
```

Suggested compilation stages:

1. Parse/semantic analysis in frontend (for Pascal, a dedicated language profile).
2. Elaborate generic types and explicit effect/region parameters.
3. Convert closures: identify captured variables, choose capture mode and environment storage.
4. Type ownership-aware MIR/CFG; run definite initialization, move/path, lifetime, alias and escape analyses.
5. Elaborate structural and resource drops on all edges.
6. Lower stackless coroutines to state frames and ready/resume CFG edges; make suspension legality explicit.
7. Lower ADT patterns to discriminator-refined blocks; avoid implicit partial moves.
8. Stackify CFG blocks, using block parameters and local temporaries.
9. Encode typed object/module, include descriptors and source spans.
10. Decode/link/verify independently of frontend; execute or lower to native.

P8 is a viable input to an SSA mid-end: lift each block-entry operand into an SSA parameter, simulate stack effects, represent ownership/loan/region tokens as effect-aware SSA values, and preserve cleanup/cancellation edges. A backend must not remove a drop, duplicate a non-Copy owner, reorder a channel commit over a dependent observable effect, or move an exception across its cleanup boundary.

For the existing Libstone ecosystem, a natural integration would be Shiba30 or a language-specific frontend producing typed AST; Firestone for types/semantics and rewrite checks; Weighstone for proven numeric/bounds facts; MLVM/AMIR adapter for eligible lowering. A new P8 verifier owns P8's explicit abstract machine contracts. These are proposed integration points, not statements about currently implemented support.

### SDK

C ABI opaque handles and C++ RAII wrappers:

```c
p8_status p8_module_load(p8_engine *, const void *, size_t, p8_module **);
p8_status p8_module_verify(const p8_module *, p8_diag_sink *);
p8_status p8_instance_create(p8_engine *, const p8_module *,
                             const p8_cap_set *, p8_instance **);
p8_status p8_instance_call(p8_instance *, p8_export_id,
                            const p8_value *, size_t, p8_result *);
p8_status p8_instance_step(p8_instance *, uint64_t fuel, p8_step_result *);
p8_status p8_instance_poll(p8_instance *, p8_event_batch *);
p8_status p8_task_cancel(p8_instance *, p8_task_id);
void      p8_instance_destroy(p8_instance *);
```

This is an illustrative ABI sketch. Define ownership of every returned handle and diagnostic, versioned struct sizes, allocation hooks, capability transfer at boundaries, thread-safety, and exact shutdown behavior before freezing it. Native import providers declare type/effect hashes, reentrancy, lifetime/retention, thread affinity and cancellation behavior. FFI marshaling of checked slices copies or pins under a bounded documented loan; host code cannot keep a borrowed VM pointer without a verified owner/lease transfer.

---

## 16. Profiles and delivery roadmap

A robust first version should avoid implementing everything as an unverified runtime intrinsic.

| Milestone/profile | Required result |
|---|---|
| P8-Core | Decoder, typed CFG/operand-stack verifier, integers/scalars, locals, calls, arrays, records, ADTs |
| P8-Own | Regions, initialized places, unique owned heap, explicit loans, slices/fat pointers, deterministic cleanup |
| P8-HO | Lexical environments, closure conversion contract, captured values/cells, safe indirect and virtual/witness calls |
| P8-Async | Stackless future/generator frames, await/resume, event loop, cancellation and scoped tasks |
| P8-CSP | Typed rendezvous/bounded channels, atomic offer selection and backpressure |
| P8-Pi | Mobile endpoints, capability transfer; optional linear session type profile |
| P8-Actor | Typed mailboxes, actor state ownership, behavior and supervision library |
| P8-Parallel | Real execution threads, TLS/task-local distinction, atomics/locks, race-aware native runtime |
| P8-DSL | Regex descriptor profile and capability-controlled command/process plans |
| P8-Legacy | Dialect-specific translators and differential execution of historical test programs |
| P8-Native | AOT/JIT lowering with verified stack/drop/region and suspension equivalence |

The type graph and verifier ownership model must come before closure and async runtime shortcuts. Statically verified programs with no advanced features should run on small embedded runtimes without linking actor or shell support.

A reference implementation should maintain a deterministic single-thread scheduler for reproducible tests even when parallel execution is implemented. A trace of scheduler choices, time/events and external effects enables replay under the same logical profile (within disclosed resource limits). Hard real-time WCET, distributed actors, remote capability transport, full formal session progress, arbitrary Rust alias models, and full legacy opcode coverage are separate profiles, not implicit promises.

### Further extension profiles

The same architecture can accommodate additional modern compiler features without changing the core execution model:

- **Parametric polymorphism and type classes:** initially monomorphize; an optional witness/dictionary ABI supports interface dispatch, trait objects and erased generics with explicit layouts.
- **Algebraic effects and delimited continuations:** an optional one-shot continuation capability owns captured frames and cleanup obligations. Resuming twice is rejected; multi-shot continuations must prove that every captured resource is safely duplicable or use explicit snapshot semantics. This is intentionally separate from stackless async and ordinary exceptions.
- **SIMD and vectors:** explicit vector types, lane widths, mask semantics, alignment and deterministic floating-point behavior; use scalar fallback or a verified target profile.
- **Reflection/metaprogramming:** expose immutable type descriptors through capabilities, not executable raw addresses; dynamic module loading is typed and verified. Source macros, specialization and inlining are frontend/compiler transformations.
- **Tracing, optimization and proof metadata:** source-level debug spans, stack snapshots without leaking resources, replayable scheduler events, independently checkable numeric/alias facts; optimization certificates are hints until checked.

### Conformance test plan

1. **Historical differential:** same small nested procedure programs executed by original P2/P4/P6 interpreters and dialect-specific P8 lowering; verify results, lexical lookup and range errors. UCSD segment imports tested separately.
2. **Verifier rejection:** stack underflow, invalid branch boundary, duplicate owned handle, use-after-move, unknown type, malformed recursive layout, overlapping exclusive loan, returning a local borrow, stale generation, uninitialized field and drop obligation mismatch.
3. **Ownership:** partial initialization, nested resource destructor order, alias disjoint fields, immutable borrow rejection, dynamic checked splits, unwind/cancellation exactly-once release.
4. **Higher-order:** recursive/mutually recursive closures, escaping by-value captures, captured mutable cell shared by two closures, FnOnce called twice (reject), wrong signature/lexical environment.
5. **Async:** pending/ready races, stale wakers, immediate completion, cancellation before/after an operation commits, frame re-entry, suspended loan/TLS violation, generator completion twice.
6. **Communication:** zero capacity rendezvous; bounded FIFO/backpressure; last sender close/drain; select single winner; losing-offer recovery; passing a channel endpoint; typed session label/duality mismatch; actor mailbox order and isolated state.
7. **Threading:** distinct TLS for two workers, task-local preserved over migration, SeqCst litmus cases, synchronized publication and guard drop.
8. **Host/literals:** malformed descriptors, regex complexity and quotas, command argument remains one element, denied process capability, pipe shutdown/cancellation, wrong native signature.
9. **Object format:** truncation, duplicate/overlapping sections, overlong LEB, huge counts, relocation to wrong symbol kind, unknown feature, invalid roots, unload with live environment or coroutine.
10. **Backend equivalence:** interpreter versus AOT/JIT for all enabled profiles; include adversarial exceptional paths and scheduler-independent observable effects, not only arithmetic values.

Verification is a property of the implementation, not of this design document. A first compiler can claim only the profiles whose independent tests pass.

---

## 17. Recommended identity

**P8 = P-code with first-class types, ownership, effects and resumable processes.**

An alternative would turn P8 into a universal register-based VM or compile all operations down to a tiny untyped byte array plus a foreign runtime. Both lose the point of the Pascal lineage. The strength of P8 should be retaining a comprehensible typed stack machine at the boundary, with rich high-level operations specified precisely enough to be checked, interpreted and lowered.

### Further reading and design influences

- Steven Pemberton and Martin Daniels, [Pascal Implementation, Chapter 10](https://homepages.cwi.nl/~steven/pascal/book/10pcode.html), [Chapter 11](https://homepages.cwi.nl/~steven/pascal/book/11assembler.html), and [Chapter 12](https://homepages.cwi.nl/~steven/pascal/book/12interpreter.html). Historical reference, not a P8 instruction specification.
- [Rust references](https://doc.rust-lang.org/stable/core/primitive.reference.html), [Send and Sync](https://doc.rust-lang.org/stable/nomicon/send-and-sync.html), [Future](https://doc.rust-lang.org/std/future/trait.Future.html). Inspirations for ownership and poll contracts; P8's initial rules are intentionally simpler.
- [WebAssembly validation algorithm](https://webassembly.github.io/spec/core/appendix/algorithm.html). Typed control/operand validation inspiration; P8 adds ownership and explicit cleanup/effects.
- C. A. R. Hoare, [Communicating Sequential Processes](https://www.cs.ox.ac.uk/publications/publication8253-abstract.html), 1978; Milner, Parrow and Walker, [A Calculus of Mobile Processes, I](https://publish.lfcs.inf.ed.ac.uk/reports/89/ECS-LFCS-89-85/). Basis for distinguishing guarded communication and mobile names.
- [Erlang system documentation: processes](https://www.erlang.org/doc/system/ref_man_processes.html). Mailbox ordering and actor runtime inspiration, not a promise of Erlang compatibility.
- [RE2 design](https://github.com/google/re2), [Rust Command API](https://doc.rust-lang.org/stable/std/process/struct.Command.html). Design inspirations for bounded regex and explicit structured process arguments.
