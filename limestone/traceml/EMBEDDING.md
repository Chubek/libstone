# Embedding portable TraceML

TraceML has two portable C interfaces. Both can be called from C99.

## CESK-Theta integer tape ABI v1

Include `<limestone/traceml.h>` and link `Limestone::traceml_api`. This library
uses the C++ CESK-Theta interpreter internally. `LIMESTONE_TRACEML_TAPE_ABI_V1`
identifies the API and wire format documented here.

```c
#include <limestone/traceml.h>

int main(void) {
  const limestone_traceml_tape_instruction_v1 instructions[] = {
    {LIMESTONE_TRACEML_TAPE_CONSTANT, 2, 0},
    {LIMESTONE_TRACEML_TAPE_ADD, 0, 0},
    {LIMESTONE_TRACEML_TAPE_PRINT, 0, 0},
    {LIMESTONE_TRACEML_TAPE_STOP, 0, 0},
  };
  const int64_t input[] = {40};
  limestone_error error;
  limestone_traceml_tape_v1 *tape =
    limestone_traceml_tape_create_v1(instructions, 4, &error);
  if (!tape) return 1;
  limestone_traceml_tape_result_v1 *result =
    limestone_traceml_tape_run_v1(tape, input, 1, NULL, &error);
  limestone_traceml_tape_destroy_v1(tape);
  if (!result) return 1;
  int ok = limestone_traceml_tape_result_output_v1(result) == 42;
  limestone_traceml_tape_result_destroy_v1(result);
  return ok ? 0 : 1;
}
```

Use `limestone_traceml_tape_verify_v1` to check instructions without retaining
a tape. Construction and deserialization both run the same structural
verifier. It checks opcodes, operand shapes, lexical index ranges and absolute
targets. Evaluation checks stack underflow, unbound locals, invalid closure
handles, and falling off the tape. Verification does not guarantee that a
valid tape terminates or that it will run successfully with a particular
stack. Errors have `limestone_status` codes and optional `limestone_error`
diagnostics. Codes above the v1 opcode range are unsupported.

Execution starts at PC 0, with the supplied integer cells as the stack (bottom
first). `CONSTANT` pushes its operand; `LOAD` reads, and `STORE` consumes and
writes a cell at a lexical index (0 is the newest binding). `LAMBDA` pushes a
run-local closure index; the corresponding `APPLY1`–`APPLY3` consume the
arguments and the index at the top of the stack. `RETURN` leaves the top value
of the call on the caller's stack. `TEST` consumes a cell and tests for nonzero;
`BRANCH` uses that flag or its initial false value to select a target.
`JUMP` and `LAMBDA` take an absolute instruction index, and `BRANCH` takes the
true index as its operand and the false index as its alternative. All unused
operand fields must be zero; `STOP` ends the run.

Integer `ADD`, `SUB`, `MUL`, and `NEG` wrap modulo 2⁶⁴; `DIV` is signed and
rejects division by zero or signed overflow. Comparisons push `0` or `1`.
`PRINT` consumes a cell and updates the output slot (initially zero); it does
not write to the host console. The result owns the final stack, output slot and
number of committed steps, including `STOP`. Stack pointers are borrowed until
result destruction. Raw cells are not typed values; any closure index in the
final stack is local to its finished run and cannot be used in a different run.

Version 1 caps tape size at 65,536 instructions. The default budget is
100,000 guest instructions. The limits per run are 512 stack cells, 256 store
cells, 64 bindings per environment, 64 closures and 128 continuations. Run
options can set the instruction budget and supply a borrowed synchronous
cancellation callback. Concurrent calls can share an immutable tape as long
as the caller keeps it alive. This ABI does not provide source-to-tape
lowering, typed heap values, foreign calls, suspension, metatracing, or
native execution.

### Wire format

`limestone_traceml_tape_serialized_size_v1` returns the exact buffer size.
`limestone_traceml_tape_serialize_v1` writes into caller-owned storage.
`limestone_traceml_tape_deserialize_v1` validates and owns a copy, so the caller
can discard the input buffer after the call.

| Offset | Size | Meaning |
| --- | ---: | --- |
| 0 | 4 | ASCII `TMLT` |
| 4 | 4 | Unsigned little-endian version, `1` |
| 8 | 4 | Unsigned little-endian instruction count, `1`–`65536` |
| 12 | 17 per instruction | 1-byte opcode, 8-byte operand, 8-byte alternative |

Instruction operands are signed two's-complement little-endian integers.
Opcode numbers are fixed by `limestone_traceml_tape_opcode_v1` and do not
encode C structs or pointer values. The size must be exactly `12 + 17 * count`;
truncated and trailing data are rejected. The format carries instructions only,
with no machine state, closure state, or native code.

### Optional Python bindings

The existing SWIG module provides `limestone.TraceTape` when built with
`LIMESTONE_BUILD_PYTHON_BINDINGS=ON`. Supply a list or tuple of
`(opcode, operand, alternative)` instruction tuples, or call
`TraceTape.from_bytes(data)` with serialized bytes. Use `to_bytes()` to
serialize and `run(stack=(), *, step_limit=None)` to get
`(stack_tuple, output, steps)`. Use the handle as a context manager or call
`close()` to release it. ABI errors raise `LimestoneError`; Python keyword
arguments allow setting the step budget.

## Standalone generated C99 ABI v1

Generated C99 modules still include `<traceml/runtime.h>` and link only
`libtraceml` (`Limestone::traceml_runtime`). They use source-level lazy
evaluation, which is distinct from the CESK-Theta integer tape ABI.
`traceml_verify_v1` checks manually built `traceml_module_v1` descriptors
without evaluating them. It validates the version, table ranges, opcode
shapes, backward edges, and lexical closure of each top-level form, including
shared subexpressions reachable at different lexical depths.
`traceml_run_v1` performs the same checks before evaluation. Module arrays
are borrowed and must have the declared length and remain immutable during
validation and execution. Generated source, runtime options and entry point
signatures are unchanged.
