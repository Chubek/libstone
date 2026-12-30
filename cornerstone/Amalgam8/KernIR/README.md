# KernIR/1

KernIR is the high-level representation and Amalgam8 plugin for configured
Millstone headers. See [KernCC](../../../millstone/kerncc/README.md) for user
workflows and scope.

The JSON document stores a single translation unit. Nodes use dense post-order
indices, children must precede parents, and semantic declaration references
are separate from tree edges. Origins are half-open offsets into `prepared`
and a logical filename/line; `original` is the filtered source. Type facts
are explicit or null. Unknown native contracts are not inferred from syntax.

The binary representation is the eight bytes `KRNIR\x01\r\n`, an unsigned
little-endian 64-bit JSON byte count, 64 ASCII lowercase SHA-256 hex digits,
and the exact canonical JSON. The digest detects corruption, not authenticity.
Parsing bounds bytes, node/edge budgets, JSON nesting and AST depth.

The backend registry separates input verification from emission. Built-ins:
AMIR, C11 inspection source, Wasm32 scalar, KrnIDL input, analysis JSON,
Markdown, and pending obligations. Native object/archive/shared-library
publication is an explicit trusted file operation, not a pure backend callback.
The shared-library path feeds the native interface input through the real
NeoTMG IDLGen pass and checks the resulting exported symbols before publication.

## Independent checked semantic CFG: KernIR-CFG/1

`am8::kernir::verify_semantic(json)` is an opt-in verifier for a **separate**
JSON contract. It neither consumes nor upgrades a KernIR/1 tree, and does not
establish that a CFG corresponds to source code. Existing replay and backend
behavior are unchanged. The caller must not treat a checked KernIR/1 capture
as a checked CFG. This API currently verifies only; no existing backend executes
or lowers this representation.

The top-level object has exactly `format` (`"KernIR-CFG/1"`), `parameters`
(an array of `{id,type}`), and nonempty `blocks`. Names are C identifiers of at
most 128 bytes, unique within their respective value and block namespaces.
Parameter types are `i32` and `ptr32`. A block has exactly `id`, `instructions`
and `terminator`; the first block is entry. Instructions execute in listed
order; the following forms are supported, with no additional fields:

* `{op:"const",id,value}`: an unsigned integer in 0..2^32-1, result i32.
* `{op:"add",id,lhs,rhs}`: i32 addition modulo 2^32, result i32.
* `{op:"eq",id,lhs,rhs}`: i32 equality, result i1.
* `{op:"load",id,address}`: read an i32 from a ptr32, result i32.
* `{op:"store",address,value}`: write an i32 to a ptr32, no result.

Terminators are `{op:"br",target}`, `{op:"cbr",condition,then,else}`
(condition i1), and `{op:"ret",value}` (value i32). Operands and targets are
names. Every block must be reachable; definitions are unique and must dominate
all uses, preceding same-block uses. Loops are permitted, but phi nodes and
block parameters are not supported. The verifier limits input to 256 parameters,
512 blocks and 4096 instructions. These limits are independent of KernIR/1.

Loads and stores are the only memory effects, ordered by control flow; neither
is implicitly volatile or atomic. `ptr32` is an opaque 32-bit address value,
not a promise of C pointer provenance, alignment, validity, bounds, aliasing,
thread safety, ABI, byte order or behavior on invalid accesses. The verifier
makes no such guarantees and does not prove memory safety. Consumers must
specify and enforce their own memory and execution environment before executing
this IR; unsupported effects, calls, pointer arithmetic, casts, alternate
return types, and extra fields are rejected, not inferred. No optimization may
infer no-alias or reorder effects merely because this verifier accepted them.
