# Dalvik Executable bytecode

`root.arch` describes all 224 standard opcodes in Android's
[Dalvik bytecode table](https://source.android.com/docs/core/runtime/dalvik-bytecode)
using the 26 ordinary [instruction formats](https://source.android.com/docs/core/runtime/instruction-formats).
It emits little-endian method instructions; assemble DEX headers and constant
pools separately.

From `archstone/ArchML`:

```sh
python3 -m archml compile stdspec/dex/root.arch -o /tmp/dex.archdb
python3 -m archml asm /tmp/dex.archdb 'move/from16 v171, v4660'
python3 -m unittest -v stdspec.dex.test_dex
```

Default compilation enables `Dex038` and `Dex039`. With the Python compiler,
`features=[]` selects the shared 035/037 encoding set and
`features=["Dex038"]` selects the 038 set. `Dex038` enables the four
polymorphic and custom invoke opcodes, and `Dex039` adds the method-handle and
method-type constants. Reserved and optimized/runtime-private opcodes are excluded.

Assembly uses Dalvik mnemonics and numeric encoded operands:

- Branches and payload references take signed **16-bit code-unit counts**
  relative to the referring opcode. Use numeric offsets: ArchML's generic
  `@label` fixups calculate byte offsets.
- Constants use signed numeric literals. For `const/high16` and
  `const-wide/high16`, supply the encoded signed high 16 bits, e.g.
  `const/high16 v0, -32768` gives the bit pattern `0x80000000`.
- Reference operands name their pool and numeric index, e.g.
  `const-string v0, string@12`.
- List forms give the word count followed by all five encoded register slots
  (including unused slots), e.g. `invoke-static 1, [v3, v0, v0, v0, v0], meth@12`.
  Range forms use count and first register, e.g.
  `invoke-static/range 2, v256, meth@12`.

The fixed-width codec checks field widths and reserved bits. It does not check
method-frame bounds, wide register pairs, invoke arity or range consistency,
pool membership, branch targets, or other DEX verifier rules. ArchSem executes
`nop`, single-word non-reference moves, narrow constants, and non-trapping
integer arithmetic, shifts, and narrow conversions. Other opcodes are
encoding-only.

## Payload data

The `packed-switch`, `sparse-switch`, and `fill-array-data` opcodes are in
ArchML. Their size-dependent payload records are handled by
`stdspec.dex.payloads`, separately from generic ArchML instruction streams.

```python
from stdspec.dex.payloads import PackedSwitch, decode_payload, encode_payload

raw = encode_payload(PackedSwitch(first_key=-2, targets=(-1, 4)), offset=4)
payload, next_offset = decode_payload(bytes(4) + raw, offset=4)
```

Offsets passed to the payload codec are four-byte-aligned **byte** positions
within a method. `encode_payload` checks placement but returns only the record;
`decode_payload` returns the next byte position. Switch targets are signed
code-unit offsets from the switch opcode, and `FillArrayData` takes raw
little-endian element bytes separately from any final pad byte.
