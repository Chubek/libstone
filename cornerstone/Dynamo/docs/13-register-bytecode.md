# 13. Toy register bytecode v1

`dynamo verify --register-bytecode PATH [--lift] [--steps COUNT] [PROJECT_DIR]`
reads the bounded **DRVM v1** toy format below. The binary path is explicit,
relative to the working directory, and need not be a project JSON contract.
The project and its JSON contracts still pass the normal validation gates.
The driver snapshots at most 98,320 bytes and sends those bytes to the host;
the host never reopens the input. This is a new binary source format, not a
change to `dynamo.register-program.v1` or to the VM's semantics.

## Wire contract

All integers are little endian, without host alignment or padding. The entire
file is one 16-byte header followed by exactly `count` 24-byte records. Entry
is instruction 0 with all registers unassigned. No trailing bytes are allowed.

| Header offset | Field | Required value |
| --- | --- | --- |
| 0 | 4 magic bytes | ASCII `DRVM` |
| 4 | u16 version | 1 |
| 6 | u16 header size | 16 |
| 8 | u32 instruction count | 1 through 4096 |
| 12 | u16 record size | 24 |
| 14 | u16 reserved | 0 |

| Record offset | Field |
| --- | --- |
| 0 | u8 opcode |
| 1 | u8 reserved, must be 0 |
| 2 | u16 destination register |
| 4 | u16 source register 0 |
| 6 | u16 source register 1 |
| 8 | u32 target instruction 0 |
| 12 | u32 target instruction 1 |
| 16 | signed i64 immediate, two's complement |

Every unused register field must equal `0xffff`; every unused target field
must equal `0xffffffff`; an unused immediate must be zero. Every used register
must be below the project's register count (at most 1024). Targets are
zero-based **instruction indices**, never byte offsets, and must be below
`count`. These checks apply even to unreachable records.

| Opcode | Existing semantic binding | Used fields |
| --- | --- | --- |
| 1 | `i64.const` | destination, immediate |
| 2 | `i64.add.checked` | destination, sources 0 and 1 |
| 3 | `i64.sub.checked` | destination, sources 0 and 1 |
| 4 | `eq` | destination, sources 0 and 1 |
| 5 | `jump` | target 0 |
| 6 | `branch` | source 0, targets 0 (true) and 1 (false) |
| 7 | `i64.return` | source 0 |

Each used opcode must resolve to exactly one operation explicitly bound to
that semantic in the register-VM profile. Missing or ambiguous bindings,
other opcodes, versions, noncanonical fields, malformed lengths and indices
are errors. There is no operation-name guessing from the numeric opcode.
The IR name comes from the project. Decoding feeds the existing Firestone
VM checker and, with `--lift`, the existing lifter unchanged. Verification
alone reports structural validity; execution still requires `--steps`.
Output and exit behavior match `--register-program`, including lift refusals
for reachable loops, incompatible live kinds and trapping executions.
See [bounded lifting](11-binary-lifting.md) for the concrete comparison's
truth conditions. Decoding or format errors produce stderr and no stdout.

## C++ API and scope

`<dynamo/register_vm_bytecode.hpp>` exposes
`decode_register_vm_bytecode(model, span<const uint8_t>)`, returning the
existing `RegisterVmProgram`. Malformed or unsupported bytes/model bindings
throw `std::invalid_argument`; format diagnostics identify the offending byte
offset where applicable. Call `check_register_vm_program` or
`lift_register_vm_program` next: decoding does not establish definite
assignment, return behavior or equivalence.

For example, from example 04, create a two-instruction toy input returning 42:

```sh
python3 - <<'PY'
from pathlib import Path
from struct import pack
header = pack('<4sHHIHH', b'DRVM', 1, 16, 2, 24, 0)
const = pack('<BBHHHIIq', 1, 0, 0, 0xffff, 0xffff, 0xffffffff, 0xffffffff, 42)
ret = pack('<BBHHHIIq', 7, 0, 0xffff, 0, 0xffff, 0xffffffff, 0xffffffff, 0)
Path('return42.drvm').write_bytes(header + const + ret)
PY
dynamo verify --register-bytecode return42.drvm --steps 2
dynamo verify --register-bytecode return42.drvm --lift
```

This slice implements raw toy bytecode ingestion only. It does not interpret
native instructions, memory, calls, symbols, relocations or objects. Yellowstone's
existing qBFD reader cannot compile in this checkout because its required
`yellowstone/common/qdsl.hpp` is absent. Object-section ingestion remains
deferred rather than replacing that reader. Sandstone's available DSymspec
surface is an encoder/catalogue, not a decoder for this new wire contract;
the referenced public SymAS and ArchML decoder directories are also absent.
Firestone remains the shared execution and verification substrate.

## Input bounds and refusal codes

The decoder reads nothing until it has refused every input that is outside the
format: the byte bound (`max_register_vm_bytecode_bytes`, 98,320 bytes) is
checked first, then the 16-byte header, magic, version, header size, record
size, the reserved field, the 1..4096 instruction count, and finally the exact
file length. Trailing bytes are refused, never ignored, and every record is
checked before its fields are read.

Each refusal is a `dynamo::InputRejected` (a `std::invalid_argument` carrying a
stable `code()`). The byte offset stays in the message text.

| Code | Class |
| --- | --- |
| `too-large` | More bytes than the format permits |
| `truncated` | Fewer bytes than the header or the declared count needs |
| `trailing-input` | Bytes after the last declared record |
| `bad-magic` | Magic is not `DRVM` |
| `bad-version` | Version is not 1 |
| `invalid-width` | Header/record size or model register count is out of range |
| `reserved-field` | A reserved or unused field is not its canonical value |
| `out-of-range` | Instruction count, register index or target index is out of range |
| `unknown-op` | Opcode has no semantic binding in the model |
| `duplicate-field` | Two operations bind the same semantic (ambiguous) |

`parse_register_vm_program` applies the same codes to `dynamo.register-program.v1`
JSON: `duplicate-field`, `trailing-input`, `too-deep` (more than 64 containers),
`too-large` (more than 1 MiB, 4096 instructions or 1024 cells), `invalid-width`,
`invalid-integer`, `lossy-round-trip` (a non-canonical decimal literal),
`malformed-arity`, `unknown-field`, `missing-field`, `invalid-name`,
`invalid-protocol`, `invalid-root`, `malformed-json` and `out-of-range`.
Operation names are declared by the project's register-VM profile, so an
undeclared name is refused by `check_register_vm_program` with `vm.opcode`
rather than by the parser.
