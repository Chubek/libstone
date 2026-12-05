# 14. Toy stack bytecode v1

`dynamo verify --stack-bytecode PATH [--steps COUNT] [PROJECT_DIR]` reads the
bounded **DSVM v1** toy format below. The binary path is explicit, relative to
the working directory, and need not be a project JSON contract. The project and
its JSON contracts still pass the normal validation gates. The driver snapshots
at most 49,168 bytes and sends those bytes to the host; the host never reopens
the input. This is a new binary source format, not a change to
`dynamo.stack-program.v1` or to the VM's semantics.

## Wire contract

All integers are little endian, without host alignment or padding. The entire
file is one 16-byte header followed by exactly `count` 12-byte records. Entry
is instruction 0 with an empty operand stack. No trailing bytes are allowed.

| Header offset | Field | Required value |
| --- | --- | --- |
| 0 | 4 magic bytes | ASCII `DSVM` |
| 4 | u16 version | 1 |
| 6 | u16 header size | 16 |
| 8 | u32 instruction count | 1 through 4096 |
| 12 | u16 record size | 12 |
| 14 | u16 reserved | 0 |

| Record offset | Field |
| --- | --- |
| 0 | u8 opcode |
| 1 | u8 reserved, must be 0 |
| 2 | u16 target instruction 0 |
| 4 | u16 target instruction 1 |
| 6 | u16 reserved, must be 0 |
| 8 | signed i32 immediate, two's complement |

Every unused target field must equal `0xffff`; an unused immediate must be
zero. Targets are zero-based **instruction indices**, never byte offsets, and
must be below `count`. These checks apply even to unreachable records.

| Opcode | Existing semantic binding | Used fields |
| --- | --- | --- |
| 1 | `i32.const` | immediate |
| 2 | `i32.add.checked` | — |
| 3 | `i32.sub.checked` | — |
| 4 | `i32.dup` | — |
| 5 | `i32.swap` | — |
| 6 | `i32.pop` | — |
| 7 | `i32.jump` | target 0 |
| 8 | `i32.branchz` | targets 0 (zero) and 1 (nonzero) |
| 9 | `i32.branchnz` | targets 0 (nonzero) and 1 (zero) |
| 10 | `i32.return` | — |

Each used opcode must resolve to exactly one operation explicitly bound to
that semantic in the stack-VM profile. Missing or ambiguous bindings, other
opcodes, versions, noncanonical fields, malformed lengths and indices are
errors. There is no operation-name guessing from the numeric opcode. The IR
name comes from the project. Decoding feeds the existing Firestone stack-VM
checker unchanged. Verification alone reports structural validity; execution
still requires `--steps`. Output and exit behavior match `--stack-program`,
including `verified`, `returned`, `budget_exhausted`, `trapped`, source
instruction budgets and diagnostics. Decoding or format errors produce stderr
and no stdout.

## C++ API and scope

`<dynamo/stack_vm_bytecode.hpp>` exposes
`decode_stack_vm_bytecode(model, span<const uint8_t>)`, returning the existing
`StackVmProgram`. Malformed or unsupported bytes/model bindings throw
`std::invalid_argument`; format diagnostics identify the offending byte offset
where applicable. Call `check_stack_vm_program` next: decoding does not
establish reachable stack heights, return behavior or absence of traps.

For example, from example 03, create a four-instruction toy input returning 42:

```sh
python3 - <<'PY'
from pathlib import Path
from struct import pack
header = pack('<4sHHIHH', b'DSVM', 1, 16, 4, 12, 0)
records = b''.join([
    pack('<BBHHHi', 1, 0, 0xffff, 0xffff, 0, 45),
    pack('<BBHHHi', 1, 0, 0xffff, 0xffff, 0, 3),
    pack('<BBHHHi', 3, 0, 0xffff, 0xffff, 0, 0),
    pack('<BBHHHi', 10, 0, 0xffff, 0xffff, 0, 0),
])
Path('return42.dsvm').write_bytes(header + records)
PY
dynamo verify --stack-bytecode return42.dsvm
dynamo verify --stack-bytecode return42.dsvm --steps 4
```

This slice implements raw toy bytecode ingestion for the scalar and control
opcodes only. It does not encode the fixed cells, internal functions or
`call_depth` of the [cell/call extension](09-stack-vm-programs.md#fixed-cells-and-internal-calls),
and it does not offer SSA lifting. It does not interpret native instructions,
objects, relocations or symbols. Yellowstone's qBFD reader remains unavailable
in this checkout (see [DRVM v1](13-register-bytecode.md)); object-section
ingestion is deferred rather than replaced. Firestone remains the shared
execution and verification substrate.

## Input bounds and refusal codes

The DSVM v1 decoder applies the same order as DRVM: the byte bound
(`max_stack_vm_bytecode_bytes`, 49,168 bytes), then the 16-byte header, magic,
version, header size, record size, the reserved field, the 1..4096 instruction
count, the exact file length and finally each 12-byte record. Trailing bytes and
noncanonical unused fields are refused at the byte offset that carries them.

`dynamo::InputRejected::code()` reports the class; the message keeps the offset.

| Code | Class |
| --- | --- |
| `too-large` | More bytes than the format permits |
| `truncated` | Fewer bytes than the header or the declared count needs |
| `trailing-input` | Bytes after the last declared record |
| `bad-magic` | Magic is not `DSVM` |
| `bad-version` | Version is not 1 |
| `invalid-width` | Header/record size is wrong or the model is not a stack VM |
| `reserved-field` | A reserved or unused field is not its canonical value |
| `out-of-range` | Instruction count or target index is out of range |
| `unknown-op` | Opcode has no semantic binding in the model |
| `duplicate-field` | Two declared operations bind the same semantic |

`parse_stack_vm_program` uses the shared JSON gates (`too-large`, `too-deep`,
`duplicate-field`, `trailing-input`, `malformed-json`, `invalid-root`) and adds
`invalid-width` for an `imm` outside `i32`, `invalid-integer`, `malformed-arity`
for a `targets` array that is empty or longer than two, `unknown-field`,
`missing-field`, `invalid-name`, `invalid-protocol` and `out-of-range`. An
undeclared operation name is refused by `check_stack_vm_program` with
`vm.opcode` because the names come from the project's stack-VM profile.
