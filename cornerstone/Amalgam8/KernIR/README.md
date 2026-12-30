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
