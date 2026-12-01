# VMWeave and native backend status

This page is the truth table for completion phases 6 (VMWeave) and 7 (native).
A backend is listed as **available** only when a tested artifact exists. An
enum value, a target triple, or a generator invocation is not evidence.

## Availability matrix

| backend | available | readiness | shipped, tested artifact | what it is not |
| --- | --- | --- | --- | --- |
| `reference_vm` | yes | prototype | bounded reference interpreter over verified bytecode (`vm.hpp`): frames, closures/upvalues, varargs, multi-results, tables, metamethods, errors, limits, coroutines and yieldable `pcall`/`xpcall`; `run_retained`/`ExecResult` keep object results alive | no full Lua 5.4 conformance; `run()` still decays object results to nil; not a sandbox |
| `vmweave` | yes | prototype | generated, inline C++17 dispatcher that fetches verified tape ABI 4 cells; supports scalar and managed frames | opcode semantics, frames and GC are shared with the reference VM; separately loaded bytecode uses reference dispatch |
| `native` (amd64) | **yes, only for an explicit `x86_64-*-linux-gnu` target on Linux x86-64** | prototype | `include/ccamr/native_amd64.hpp`: in-process W^X machine-code emitter and executor for the documented verified-bytecode subset, plus `native_object::emit_relocatable()` which writes a real relocatable ELF64 object (sections, symbols, `SHT_RELA` relocations) for the same subset | not a link-ready Lua artifact (the runtime helper symbol is intentionally undefined and no linker runs); not Lua 5.4 code generation for strings/tables/upvalues/varargs/metamethods/coroutines; not a sandbox |
| `native` (aarch64) | JIT on matching Linux hosts; cross-host emission | prototype | AAPCS64 scalar code, W^X execution, linkable ELF64 | managed values and full Lua lowering |
| `native` (riscv64) | JIT on matching Linux hosts; cross-host emission | prototype | LP64D scalar code (M/F/D), W^X execution, linkable ELF64 | managed values and full Lua lowering |

`ccamr::backend_inventory()`, `ccamr::backend_status(target)` and
`ccamr::backend_report()` in `include/ccamr/backends.hpp` encode the same
matrix. `tests/backend_test.cpp` asserts the VMWeave/reference rows;
`tests/native_test.cpp` asserts the native row.

Native amd64 availability is deliberately **explicit-target only**:
`backend_status({Backend::native, Architecture::amd64, ""})` stays
unavailable, because the empty target means "host/default" and must not claim
host JIT. Passing the recognized triple `x86_64-unknown-linux-gnu` (or
`x86_64-linux-gnu`) on a Linux x86-64 build returns `available=true` and
`readiness=prototype` with a precise detail string. On any other host the
same triple returns unavailable with a host blocker. `backend_inventory()`
reports native readiness for explicit targets through `backend_status`;
`backend_report()` prints both the per-architecture rows and explicit-triple
rows so the distinction is machine-readable. The C++17 consumer needs no
macro, extra dependency or build-time tool: `native_amd64.hpp` is a normal
header, and the host guard is
`#if defined(__linux__) && (defined(__x86_64__) || defined(__amd64__))`.

## VMWeave generated dispatch

The VMWeave CLI supplies opcode numbers, operand metadata, and the dispatch
switch. `vmweave/package_runtime.py` generates the installed
`include/ccamr/generated_vmweave_dispatch.hpp`; see
[`vmweave/README.md`](../vmweave/README.md) for reproduction. The dispatcher
fetches tape cells in every tape-owned frame, including frames that perform
calls, closures, metamethods and GC operations. A bytecode projection supplies
verification and frame metadata. ABI 4 preserves the safepoint cleanup flag;
object constants and `JMP` with nonzero goto metadata are rejected.

`TapeStats::path` reports `generated_dispatch` for tape-only execution and
`mixed_dispatch` when a dynamically loaded chunk runs reference bytecode.
`backend_test` covers focused dispatch cases and 50 differential programs.
Numeric `for` uses generated dispatch for `FORPREP` and `FORLOOP`; these
opcodes are outside the native scalar subset.

### Historical VMWeave prototype

The remainder of this section describes the earlier hand-written cell
interpreter and reference fallback, superseded by generated tape dispatch.

`vmweave/ccamr_bytecode.lua` is a real VMWeave description of the CCAMR tape
ABI. It pins the opcode numbers to `include/ccamr/generated_opcodes.hpp` and
`amalgam8/Opcodes.am8`, records each instruction's operand arity (`cell`/`label`
operands, at most 16), and declares the scalar ABI state (`ccamr_value_abi`,
`ccamr_slot_limit`, `ccamr_const_count`, `ccamr_proto_count`,
`ccamr_upvalue_count`, `ccamr_frame_limit`, `ccamr_gc_epoch`,
`ccamr_error_code`, `ccamr_yield_state`, `ccamr_safepoint_pc`,
`ccamr_dispatched`). The generated C is a deterministic **structural tape
validator**: opcode identity, operand count, flow category, stack effect and
bounds. It does not execute Lua semantics.

The shipped executor is `include/ccamr/vmweave_runtime.hpp`, written by hand and
reviewed as ordinary header-only C++17. It consumes the validated **tape**
(not a caller-provided `Program`): `lower_to_tape` first, then `verify_tape`.
`run_tape` has two engines over that gated tape, and `TapeStats::path` reports
which one produced the result:

1. **Cell interpreter** (independent tape execution): `NOP`, `LOADK`/`NIL`/
   `BOOL`, `MOVE`, integer/float arithmetic and bitwise operations with Lua
   5.4 wrapping, `UNM`, `NOT`, primitive numeric/string comparisons, string
   `LEN`/`CONCAT`, `JMP`, `BRANCH`, `SAFEPOINT` (counted) and single-result
   `RETURN`. It has no heap, frames or side effects. If it meets an object
   operand, an unsupported opcode or a multi-result list, it raises an internal
   "unsupported" signal and defers *before* producing a value.
2. **Decoded tape -> reference machine**: `tape_to_program` reconstructs the
   verified bytecode form from the same tape cells, then the reference machine
   executes it. This path provides tables, constructors, index/assign,
   calls/method/tail calls, closures and shared upvalues, varargs, metamethod
   dispatch, multi-results, `ERROR`/runtime errors and coroutines. It shares
   the reference object/frame model instead of duplicating a second one; the
   tape decode is still the input, so a lowering that lost an operand would be
   caught by the differential tests.

Both engines are bounded by `Limits`; a tape that `lower_to_tape` or
`verify_tape` rejects never reaches either engine, so unsupported tapes fail
with a precise reason rather than executing wrongly.

## Lowering verified bytecode into the tape

`include/ccamr/tape.hpp` defines the real tape container and the pipeline:

1. `lower_to_tape(const Program&, Limits)` calls `verify(program)` and maps
   every instruction into the pinned ABI: opcode number, operand cells in the
   exact order `vmweave/ccamr_bytecode.lua` declares (`TAILCALL` is `b,aux`;
   `CALL`/`MM`/`RESUME` are `a,b,c,aux`; `MMUN` is `a,b,aux`; `METHOD` is
   `a,b,c,d,aux`), the prototype constant pool, frame sizes/parameters,
   upvalue descriptors, safepoints and error/close/yield regions.
2. `verify_tape(const Tape&, Limits)` is the runtime gate: ABI/format version,
   opcode range, operand arity (unused cells must be zero), non-negative cell
   range, jump/label targets, constant/upvalue/prototype indices, frame sizes
   and region bounds.
3. `tape_to_program(const Tape&)` reconstructs the bytecode form (rebuilding the
   conservative slot-lifetime table), so lowering round-trips byte-identically:
   `lower(program) == lower(tape_to_program(lower(program)))` for the tested
   corpus.
4. `TapeExecutor`/`run_tape` validate and execute that tape. Native code is
   never involved.

Lowering **rejects rather than guesses**:

* `JMP`'s `goto`/live-local metadata (`b`,`c`) is not in the tape ABI; a JMP
  carrying it is rejected instead of silently dropped. Source `goto` lowering
  emits only the target, so ordinary programs still lower.
* Negative/out-of-`kMaxOperand` cells and unknown opcodes are rejected.

Tape ABI 3 widened `SETLIST` to its four real operands (`a,b,c,aux`). Tape ABI
2 pinned only three cells, which made constructors with a trailing multi-result
call (for example `{0, f()}`) unlowerable; ABI 3 round-trips and executes them
through the decoded reference-machine path.

Differential evidence (`tests/backend_test.cpp`, printed on every run): 50
source programs are lowered to tapes and compared with `run()`; every value is
identical and every error has identical text, 0 mismatches, all through
`TapePath::generated_dispatch` with zero fallbacks. The managed corpus covers
table construction/index/assign, calls, method calls, tail calls, closures with
shared upvalues, varargs, `__index`/`__newindex`/`__add`/`__eq`/
`__len`/`__concat`/`__call`, multiple results and coroutine resume. A separate
29-program block asserts `generated_dispatch` with zero fallbacks for managed
frames, and seven error programs check exact error parity for `'x' + 1`,
`1 // 0`, a nil index chain, `error('boom')`, an error object and two malformed
numeric `for` ranges. The `cell_interpreter` and `reference_machine` paths
remain in the `TapePath` enum as legacy values but are no longer produced. The
reference interpreter is the oracle; the tape path is never allowed to return a
wrong value silently. There is still no Lua 5.4 conformance claim for either
path.

### Why generated C is not embedded as a header

`vmweave-cli --emit-c-bundle` concatenates the header and all component
`#include`s into one translation unit. Most API entry points in that unit are
**external** definitions (`int CCAMRBytecode_run(...)`,
`int CCAMRBytecode_step(...)`, `int CCAMRBytecode_compile(...)`, every handler),
not `inline`. Including the bundle from two translation units therefore fails
at link time with `multiple definition`. That was measured. The reviewed,
deterministic generator output is checked in at **`vmweave/generated/`** as a
**non-consumer artifact**: it is not under `include/`, not installed by CMake,
not compiled or tested by the consumer build, and only documents the exact ABI
the hand-written header implements. Its provenance and reproduction command are
in `vmweave/generated/README.md`. The measured failure:

```sh
vmweave-cli --emit-c-bundle vmweave/ccamr_bytecode.lua > /tmp/bundle.json
# extract c_source into /tmp/odr_probe.hpp, include it from two .cpp files
g++ -std=c++17 -I/tmp -c /tmp/a.cpp /tmp/b.cpp
# => ld: multiple definition of `CCAMRBytecode_run', `CCAMRBytecode_OP_ADD', ...
```

Textually rewriting each definition to `static inline` would hide that
symptom, but the result would still be an unreviewed generated wrapper with
per-TU static metadata and a text-tape compiler, not a reviewed runtime. This
tree instead hand-writes the ABI-compatible runtime, which is the option the
task explicitly allows.

### Reproduction and non-consumer generated artifact

```sh
VMWEAVE=/mnt/nvme/libstone/build/llsynth-vmgen-limestone-mk/vmweave/vmweave-cli
"$VMWEAVE" --check vmweave/ccamr_bytecode.lua
rm -rf /tmp/ccamr-vmweave && mkdir -p /tmp/ccamr-vmweave
"$VMWEAVE" --generate -o /tmp/ccamr-vmweave vmweave/ccamr_bytecode.lua
diff -r --exclude=README.md /tmp/ccamr-vmweave vmweave/generated
"$VMWEAVE" --emit-c-bundle vmweave/ccamr_bytecode.lua > /tmp/ccamr-vmweave.json
```

The checked-in artifact path is `vmweave/generated/` (files
`CCAMRBytecode.{c,h,compile,dispatch,insncode,opcode,stk00,tape,token}`). It is
deliberately **not** under `include/ccamr`, is not installed and is not compiled
by any CMake target: it exists only so reviewers can diff generated output and
so the ABI provenance is reproducible. Reproducing generation must produce
byte-identical output; the command above diffs the two trees.

`tests/backend_test.cpp` also round-trips the tape, checks each of the 64 pinned
operand counts against the spec, feeds malformed tapes to the runtime gate, and
differentially executes the generated dispatch against `run()`.

`tests/backend_test.cpp` runs `--check` and `--generate` when `$VMWEAVE_CLI` (or
the prebuilt path above) is executable, verifies pinned `#define` opcode values
and the external-symbol shape, and prints a clean skip otherwise. The consumer
path never invokes a generator or a subprocess.

`vmweave/integer_prototype.lua` and `tests/vmweave_smoke.c` remain the original
`(20 + 1) * 2` smoke path for the external VMWeave tool; they are not CCAMR
bytecode and are not compiled into the library.

## Wrapping integers vs. VMWeave's trapping arithmetic

VMWeave's generated concrete bodies use C `int64_t` expressions such as
`a + b`, `a * b`, `-a`. Signed overflow is undefined in C/C++ (UBSan reports it;
some targets trap), while Lua 5.4 integer arithmetic wraps modulo 2^64. The
tape runtime therefore never uses those generated bodies:

* `ccamr::vmweave::wrap_add/sub/mul/neg` delegate to `value.hpp`'s reviewed
  two's-complement helpers (unsigned arithmetic + bit reinterpretation).
* `wrap_idiv`/`wrap_mod` implement Lua floor semantics, including
  `mininteger // -1 -> mininteger` and `x % -1 -> 0`.
* `logical_shift` delegates to Lua's logical shift: `|count| >= 64` gives 0 and
  a negative count shifts the other way.
* The executor dispatches arithmetic through `ccamr::arith`, the same routine as
  the reference evaluator, so the two cannot drift.

Verified by `tests/backend_test.cpp`: the compiled program
`return 9223372036854775807 + 1` executes through the tape runtime to
`INT64_MIN`; `7 // -2`, `-7 % 3`, `1 << 70` and `-1 >> 1` match Lua 5.4.
`native/amd64_emit.hpp` executes the same wrapping cases as real machine code
(`add rax, rsi`, `sub rax, rsi`, `imul rax, rsi`, `neg rax`) in W^X memory.

## Native: a real amd64 subset (prototype)

`include/ccamr/native_amd64.hpp` is the installed, header-only native backend.
It compiles a `ccamr::Program` (which it re-verifies with
`ccamr::verify`) into a concatenated machine-code image, copies it into an
anonymous `mmap(PROT_READ|PROT_WRITE)` mapping, changes the mapping to
`PROT_READ|PROT_EXEC`, and calls it in-process. No compiler, assembler, linker,
subprocess, generated C or third-party runtime is invoked, and no page is ever
writable and executable at the same time. The mapping is released with
`munmap` when the `NativeModule` is destroyed or moved from.

### Documented supported subset

A program is accepted only when every prototype passes static validation;
one unsupported instruction rejects the whole program with a precise
`NativeModule::error()` instead of emitting partial code.

* Values in the native register file: nil, boolean, 64-bit integer, IEEE-754
  double and an internal closure tag. String, table, userdata and captured
  object values are outside the subset.
* Constants: nil, boolean, integer and float `LOADK`; `LOADNIL`, `LOADBOOL`,
  `MOVE`.
* Integer and float arithmetic: `ADD`, `SUB`, `MUL` have inline integer
  (`add`/`sub`/`imul`) and SSE2 double (`addsd`/`subsd`/`mulsd`) fast paths;
  `DIV`, `IDIV`, `MOD`, `POW`, `UNM` and the bitwise/shift opcodes use the
  same reviewed `ccamr::arith` semantics through the context helper when a
  fast path does not apply. Integer wrapping, floor division, `%`, `^` and
  Lua's shift rules therefore match the reference VM.
* Comparisons: `EQ`, `NE`, `LT`, `LE`, `GT`, `GE` have integer (`cmp` +
  `setcc`) and SSE2 double (`ucomisd`, NaN-aware unordered path) fast paths
  and a shared helper for mixed numeric types. `NOT` is emitted inline.
* Control flow: `JMP`, `BRANCH`, `SAFEPOINT` (counted) and `NOP`.
* `CLOSURE` creates an internal prototype id; `CALL` dispatches through
  `NativeContext::functions` (the documented C ABI shim) with the SysV AMD64
  argument registers. `RETURN` supports fixed and open result lists.
* `ERROR` calls the context error hook and returns `raised`; a native that
  exceeds `Limits::instructions` returns `limit` (the step counter is checked
  before every instruction, so loops cannot hang).
* Refused explicitly: strings, tables, `GETTABLE`/`SETTABLE`/`SETLIST`,
  `VARARG`, `TAILCALL`, `METHOD`, metamethods, coroutines/`RESUME`/`YIELD`,
  `TBC`/`CLOSE`, `GETUPVAL`/`SETUPVAL` and any opcode outside the list above.
  In particular, a closure whose body reads an upvalue is refused even though
  the `CLOSURE` instruction itself lowers.

### C ABI shim

The runtime ABI is a documented plain C++ struct, not a language extension:

```cpp
enum class NativeTag : std::uint32_t { nil, boolean, integer, floating, closure };
struct NativeValue { std::uint32_t tag; std::uint32_t aux; std::uint64_t bits; };
using NativeEntry = std::int32_t (*)(NativeContext*, const NativeValue* args,
                                     std::uint32_t nargs, NativeValue* out,
                                     std::uint32_t out_capacity,
                                     std::uint32_t* out_count);
struct NativeContext {
    const NativeEntry* functions;   // +0
    std::uint32_t function_count;   // +8
    std::uint64_t steps;            // +16
    std::uint64_t step_limit;       // +24
    NativeArithFn arith;            // +32
    NativeCompareFn compare;        // +40
    NativeErrorFn error;            // +48
    std::int32_t status;            // +56
    char message[160];              // +64
};
```

`NativeValue` is exactly two 64-bit words (tag at offset 0, payload at 8).
Every emitted function receives the context in `rdi`, arguments in `rsi`,
`nargs` in `edx`, the result array in `rcx`, its capacity in `r8d` and the
result-count pointer in `r9`. It preserves `rbx`, `r12`-`r15` and the SysV
stack alignment. Slot `n` is always `[r14 + n*16]`; the fixed scratch set is
`rax`/`rcx`/`rdx`/`rsi`/`rdi`/`r8`-`r11` for instruction-local values and
`rbx`/`r12`-`r15` for the context, output pointer, output count, frame base and
capacity. Virtual slots live in the emitted function's own stack frame, which
is zero-initialised (nil) and filled from the argument array.

### Representative exact encodings

`native_amd64::encoding_examples()` returns the exact byte sequences used by
tests and documentation. For a program whose operand is slot 1 (`0x10`):

| instruction | bytes |
| --- | --- |
| `mov rax,[r14+0x10]` | `49 8b 84 26 10 00 00 00` |
| `add rax,[r14+0x10]` | `49 03 84 26 10 00 00 00` |
| `sub rax,[r14+0x10]` | `49 2b 84 26 10 00 00 00` |
| `imul rax,rcx` | `48 0f af c1` |
| `movsd xmm0,[r14+0x10]` | `f2 41 0f 10 84 26 10 00 00 00` |
| `mulsd xmm0,xmm1` | `f2 0f 59 c1` |
| `cmp rax,rcx` | `48 39 c8` |
| `setl al` | `0f 9c c0` |
| `neg rax` | `48 f7 d8` |
| `call rax` | `ff d0` |
| `ret` | `c3` |

The ModRM byte `84` (mod=10, reg=000, r/m=100) plus SIB `26` (scale=0,
index=none, base=r14) is the `[r14+disp32]` addressing form; REX.B (`0x41`)
selects r14/r15, and REX.W (`0x48`/`0x49`) selects 64-bit operands. The test
asserts these exact vectors and also searches the generated code for the same
representative sequences.


### Object-level evidence: relocatable ELF64

`native_amd64::native_object::emit_relocatable(program, limits, options)` writes
a deterministic relocatable object for exactly the subset the in-process emitter
accepts (it calls `NativeModule::compile` first, so a refused program is refused
here too with the same reason). The returned `ObjectImage` carries the bytes and
the emitter's intent (symbols, relocations, section indices); the test parses the
bytes again with an independent reader, so the evidence is not the writer's own
word.

Fixed section layout: `.text` (PROGBITS, ALLOC|EXECINSTR, align 16) containing a
24-byte `ccamr_native_entry` wrapper followed at `+0x20` by the lowered machine
image as `ccamr_native_program`; `.rodata` (`ccamr_native_banner`,
`ccamr-amd64-object/1`); `.data` (16-byte `ccamr_native_abi`: magic `CCAMRA64`,
object ABI `0x00010000`, zero flags); `.rela.text`; `.symtab`; `.strtab`;
`.shstrtab`. The symbol table holds the null entry, `STT_FILE`, three
`STT_SECTION` entries, the globals above and the undefined
`ccamr_native_arith_impl`. The wrapper is real machine code:

```
55                push rbp
48 89 e5          mov  rbp, rsp
48 8d 05 <PC32>   lea  rax, [rip + ccamr_native_banner]   R_X86_64_PC32  +(-4)
48 8b 00          mov  rax, [rax]
e8 <PLT32>        call ccamr_native_arith_impl            R_X86_64_PLT32 +(-4)
48 89 ec          mov  rsp, rbp
5d                pop  rbp
c3                ret
```

Both relocation *fields* are zero in the object and named in `.rela.text`
(offsets `0x07` and `0x0f`), which is what a loader/linker consumes. Recorded
independent inspection of the object emitted for `return (1 + 2) * 3`
(`readelf` from GNU binutils, run outside the library, no subprocess is used at
consumer run time):

```
$ readelf -h obj.o | grep -E 'Type|Machine|Number of section'
  Type:                              REL (Relocatable file)
  Machine:                           Advanced Micro Devices X86-64
  Number of section headers:         8

$ readelf -S -W obj.o
  [ 1] .text     PROGBITS 0000000000000000 000040 000400 00  AX  0  0 16
  [ 2] .rodata   PROGBITS 0000000000000000 000440 000015 00   A  0  0  1
  [ 3] .data     PROGBITS 0000000000000000 000458 000010 00  WA  0  0  8
  [ 4] .rela.text     RELA 0000000000000000 000468 000030 18     5  1  8
  [ 5] .symtab   SYMTAB   0000000000000000 000498 0000d8 18     6  9  8
  [ 6] .strtab   STRTAB   0000000000000000 000570 00007a 00     0  0  1
  [ 7] .shstrtab STRTAB   0000000000000000 0005ea 00003a 00     0  0  1

$ readelf -s -W obj.o
     1: 0000000000000000     0 FILE    LOCAL  DEFAULT  ABS ccamr_native_amd64.hpp
     2: 0000000000000000     0 SECTION LOCAL  DEFAULT    1 .text
     5: 0000000000000000    24 FUNC    GLOBAL DEFAULT    1 ccamr_native_entry
     6: 0000000000000020   992 FUNC    GLOBAL DEFAULT    1 ccamr_native_program
     7: 0000000000000000    16 OBJECT  GLOBAL DEFAULT    3 ccamr_native_abi
     8: 0000000000000000    21 OBJECT  GLOBAL DEFAULT    2 ccamr_native_banner
     9: 0000000000000000     0 NOTYPE  GLOBAL DEFAULT  UND ccamr_native_arith_impl

$ readelf -r -W obj.o
0000000000000007  ...02 R_X86_64_PC32  0000000000000000 ccamr_native_banner - 4
000000000000000f  ...04 R_X86_64_PLT32 0000000000000000 ccamr_native_arith_impl - 4
```

`symtab`'s `sh_info` is `9` (first global symbol) and the `.rela.text` `r_info`
high halves resolve to those names through `.strtab`. This is **object-level
evidence, not a linkable runtime**: the arithmetic helper is an inline
header-only function, so its symbol is deliberately undefined and nothing in the
library links or loads this object. `tests/native_test.cpp::check_relocatable_object()`
asserts the ELF identity, section types/flags/alignment/`entsize`, the linking
indices (`rela -> symtab -> strtab`, `rela.sh_info -> .text`), every symbol, both
relocations (type, addend, target name, offset inside `.text`, unrelocated
zero field, preceding opcode), that `.text` embeds `NativeModule::image()`
verbatim, determinism across two emissions, banner-option sensitivity, and
refusal parity for an unsupported program. The corpus is compiled and executed
in W^X memory by the tests above, so the bytes in `.text` are the same bytes that
are proven to run.

Nothing here claims a linker, a loader, a foreign-symbol ABI or Lua 5.4
conformance. The AArch64 and RV64 object path is described below.

### What the native tests prove

`tests/native_test.cpp` compiles the documented subset, executes the machine
code in W^X memory, and compares the result against `ccamr::run` for a
deterministic corpus covering wrapping integers, integer/float/mixed
arithmetic, `//`, `%`, `^`, bitwise/shift, integer and float comparisons
including NaN, `not`, branches, loops, direct `CLOSURE`/`CALL`, fixed and open
returns and multi-result locals. It also checks:

* exact byte sequences for representative instructions;
* every emitted function's prologue/epilogue and `ret`;
* a step-limited infinite loop exits with `NativeStatus::limit` rather than
  hanging;
* `1 // 0` exits with `NativeStatus::arithmetic_error` and a message;
* `{1,2}`, a string constant and a global library call are refused at compile
  time with a non-empty reason and cannot execute;
* `backend_status` reports explicit amd64 as available prototype, empty target
   as unavailable, and `backend_report()` prints the per-target rows.

The legacy non-installed `native/amd64_emit.hpp` four-instruction proof of
concept is kept only for its existing byte-level regression test. It is not
the installed backend and does not lower bytecode.

### Honest limits

The native backend is a real, tested code generator for the subset above, not
a Lua compiler. There is no lowering for tables, strings, userdata, closures
with captured upvalues, varargs, metamethods, coroutine suspension, GC
safepoints/stack maps, `__close` unwinding, foreign native calls,
relocations/object writing/linking or position-independent call stubs into
other libraries. `NativeContext::functions` is an in-process function table,
not an ELF symbol resolver. The step counter is a limit, not a security
boundary.

## AArch64 and RV64 scalar backends

`include/ccamr/native_risc.hpp` provides `native_risc::emit`,
`native_risc::emit_relocatable`, and `native_risc::NativeModule::compile`.
Emission works across hosts. JIT execution requires a matching little-endian
Linux host; the RV64 runtime uses LP64D with M/F/D instructions. The emitter
resolves internal branch fixups. An external development linker can link the
ELF64 object with a caller supplying the native context and prototype function
table.

The subset covers nil, booleans, integers, floats, arithmetic and comparisons,
scalar control flow, capture-free calls with fixed arguments, bounded
multi-result returns, and error and limit exits. Managed values, captured
upvalues, variadic closures, tail calls and open call arguments are refused.
Numeric `for` uses `FORPREP` and `FORLOOP` in the reference and VMWeave VMs;
the three native backends currently reject these opcodes at preflight.
`tests/native_risc_test.cpp` exercises both emitters and, on matching targets,
execution. At the milestone that recorded it, QEMU user emulation (reported then
as version 11.1.3) ran the W^X JIT and a statically linked ELF64 object on each
target with Linux-musl fixtures. No hardware run is claimed. This host has no
QEMU and no Arm or RISC-V target, so those runs were not repeated here;
`backend_status` reports both JITs unavailable on it and the test asserts that
the foreign JIT is refused while the objects still emit.

## Not implemented

* A separate VMWeave implementation of object semantics, frame handling, or
  GC. The generated tape dispatcher reuses these parts of CCAMR.
* JMP goto/live-local metadata lowering; rejected with a specific error rather
  than a lossy tape. `SETLIST` is now fully carried by tape ABI 3.
* Lua 5.4 conformance for the tape path: the corpus is `tests/backend_test.cpp`
  only, not the upstream suite.
* Native Lua code generation beyond the documented subsets, including GC
  stack maps and a coroutine/exception unwinding ABI.
