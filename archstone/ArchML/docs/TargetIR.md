# Architecture-specific target IR

ArchML's classic eight IRs remain unchanged. The new **target-ir**
representation is a standalone instruction-level IR, deliberately separate
from the classic physical register allocator and native ELF pipeline. It
represents all 18 bundled profiles, including textual PTX and DXIL intrinsic
calls, and any custom validated ArchDB.

```sh
python3 -m archml irgen target-ir -o /tmp/all-target-ir
python3 -m archml compile stdspec/spir-v/root.arch -o /tmp/spv.archdb
python3 -m archml irgen target-ir /tmp/spv.archdb -o /tmp/spv-ir
python3 -m archml ir-lift /tmp/spv.archdb raw-records.bin -o /tmp/records.json
python3 -m archml ir-emit /tmp/spv.archdb /tmp/records.json -o /tmp/raw-records.bin
```

The generated `IR.h`, `IR.c` provide portable C99 architecture/operation
lookups, numeric and symbolic operand validation, a bounded record builder
and whole-record-sequence structural verification. Numeric operands are
canonical decimal strings, so the C verifier does not truncate arbitrary
integer widths at 64 bits. Record storage, operand arrays and strings are
owned by the caller and must remain unchanged during use. The generated
metadata is immutable and does not perform I/O. `TargetIR.json` includes
execution model, address spaces, register and architectural state resources,
types, features, ABI metadata, operand roles, exact encoding layouts, and
existing executable ArchSem programs if present. Unknown semantics remain
unknown. Classic full IR generation emits the same catalogue alongside
its existing artifacts; it does not turn textual operations into invented
machine instructions.

## Core declarations

The optional source-level `ir_model` declares execution and module facts:

```archml
ir_model TargetIR {
    execution = ssa;
    container = "SPIR-V-module";
    control = structured;
    type_system = typed;
    register_scope = function;
    address_spaces = ["Function", "Workgroup"];
}
ir_op OpFunctionCall {
    mnemonic = "OpFunctionCall";
    opcode = 57;
    wire = wordcount16_opcode16;
    effect = call;
    operands {
        in result_type: type_id<32> range [1..4294967295];
        out result_id: value_id<32> range [1..4294967295];
        in function: value_id<32> range [1..4294967295];
        in arguments: value_id<32>* range [1..4294967295];
    }
}
```

Execution models: register, stack, virtual_register, ssa, simt, unknown.
Control: structured, unstructured, mixed, unknown. Type systems: bits,
typed, managed, unknown. Register scope: global, function, lane, none,
unknown. Address spaces are explicit descriptive names rather than physical
address assumptions. Legacy sources without these declarations compile as
before, with unknown execution/type facts. ArchDB remains schema version 1;
optional `ir_model` and `ir_operations` are validated at every database
boundary.

An `ir_op` may reference an existing fixed instruction with `encoding =
InstructionName;`; its operand order/names, widths, and representable
ranges must agree. Such an overlay can refine roles/directions without
changing the raw codec. A standalone operation needs no binary encoding.
The optional `opcode` is an operation identifier (e.g. DXIL i32 intrinsic
argument), not proof of standalone binary encoding. The optional
`assembly` is a validated single-record text template, not a module writer.
Effects are descriptive categories, not proofs; executable semantics still
come only from validated ArchSem.

Numeric operand kinds: bits, uint, sint, register, value_id, type_id,
label_id, enum, mask, string_index, type_index, field_index, method_index,
prototype_index, callsite_index, method_handle_index, branch_offset.
Symbolic operand kinds: string, symbol, register_name, type_name, resource,
label. `?`, `*`, and `+` distinguish optional, zero-or-more and
one-or-more operands. Bounds are checked during compilation and record
validation. Repeated inputs are JSON arrays; missing optional values are
omitted. Numeric ID bounds and types are record-level constraints, not
global uniqueness or dominance proofs.

The `wordcount16_opcode16` wire contract uses a little-endian first word
with a 16-bit opcode and 16-bit total word count. Subsequent 32-bit operands
and UTF-8 strings (NUL-terminated, zero-padded to the next word) are
encoded/decoded from descriptors; optional or repeated operands must be
last. Profile fixed instruction encodings must use compatible framing.
The SPIR-V and OpenCL profiles provide selected variable forms including
entry points, names, strings, extension imports, function types, multiword
constants, structures, and (generic SPIR-V) function calls and access chains.
When a variable descriptor overlaps a narrower legacy fixed form, lifting
chooses the fixed form; encoding remains byte-exact. No SPIR-V module header,
capability validation, ID dominance, full type checking, or environment
verification is implied.

## Python API and CLI

```python
from archml.compiler import compile_file
from archml.irgen.api import TargetIR

ir = TargetIR(compile_file("stdspec/directx/root.arch"))
record = ir.record("ThreadId", {"result": "%id", "component": 1})
program = ir.program([record])
assert ir.render(program) == "%id = call i32 @dx.op.threadId.i32(i32 93, i32 1)\n"
# ir.encode(program) raises: DXIL intrinsic calls are not raw encodings.
```

`TargetIR.lift(bytes)` and `encode(program)` are lossless for supported
raw encodings. `from_assembly(source)` invokes the existing ArchML
assembler (fixed instruction forms only). `render(program)` returns
canonical fixed assembly, a declared textual template, or a structured
JSON line for operations without a textual syntax template. IR JSON binds
the exact ArchDB SHA-256, preventing accidental replay under another
architecture or feature set. JSON-compatible API functions `target_ir_program`,
`target_ir_lift` (hex input), `target_ir_encode` (hex output),
`target_ir_render`, and `target_ir_catalogue` are exported through
`archml.irgen.api.dispatch`. CLI `ir-lift --format assembly` and
`ir-emit --format text` expose these paths.

DEX includes typed method/field/type/string/prototype and other pool index
roles, virtual registers and signed branch displacements. The original DEX
codec remains permissive; this is not a DEX container or verifier. JVM, CLR,
and WebAssembly retain their stack resources and available ArchSem effects.
AMD GPU includes SIMT metadata without pretending scalar register forms
represent all lanes. DXIL models the four reviewed compute-ID intrinsic
operations and NVPTX the reviewed textual integer fixture. The existing
`target-compile` providers remain the way to produce actual external
toolchain containers or GPU artifacts. No claim is made for native
compilation from generic SSA to unrestricted DXIL, PTX, SPIR-V, DEX or all
other profiles. The target IR captures instructions; it does not implement
global control-flow, module verification, a full compiler instruction
selector, or a device runtime.

## Verification

`python3 -m unittest discover -s tests -p test_target_ir.py` exercises all
18 profiles, every fixed instruction at minimum/maximum/random operands,
golden byte streams, independent word framing, DXIL/PTX textual output,
invalid descriptors/values, fingerprint rejection, strict C99 generated
record validation and CLI round trips. Existing compiler, target facts,
classic generation and standard pipeline tests remain separate.
