# SequentIR v1 serialization

The scalar `Program` model is described by [`schema.asdl`](schema.asdl).
Text follows [`grammar.ebnf`](grammar.ebnf). Each serialization input and
output is checked by the SequentIR verifier.

## Structural JSON

The root is a UTF-8 JSON object with integral `"version": 1`, `"externals"`,
and `"functions"`. The type names in this table describe the values of the
object fields. Fields are required; unknown and duplicate keys are invalid.
Object member order is insignificant, but array order is preserved.

| Object | Fields |
|---|---|
| Program | `version: 1`, `externals: External[]`, `functions: Function[]` |
| External | `name: string`, `c_symbol: string`, `python_module: string`, `python_symbol: string`, `args: Type[]`, `result: Type` |
| Function | `name: string`, `result: Type`, `joins: Join[]` |
| Join | `name: string`, `params: Binding[]`, `cuts: Cut[]`, `exit: Transfer` |
| Type | `storage: "u32" or "bool"`, `usage: "unrestricted", "affine", or "linear"` |
| Binding | `name: string`, `type: Type` |
| Cut | `op: string`, `args: Operand[]`, `into: Binding` |
| Edge | `target: string`, `args: Operand[]` |
| Transfer (`return`) | `kind: "return"`, `value: Operand` |
| Transfer (`jump`) | `kind: "jump"`, `target: Edge` |
| Transfer (`branch`) | `kind: "branch"`, `condition: Operand`, `yes: Edge`, `no: Edge` |

An operand is a JSON string containing an SSA local name, `"true"`, `"false"`,
or a decimal u32 literal. This preserves literal spelling, including leading
zeroes. For example:

```json
{
  "version": 1,
  "externals": [],
  "functions": [{
    "name": "answer",
    "result": {"storage": "u32", "usage": "unrestricted"},
    "joins": [{
      "name": "entry",
      "params": [],
      "cuts": [],
      "exit": {"kind": "return", "value": "42"}
    }]
  }]
}
```

`serialize_json` and `deserialize_json` in `sequentir/serialization.hpp`
allow at most eight MiB per document, including input whitespace. The caller
can specify a smaller limit. Input allows up to nine nested containers
(objects or arrays), including the root. A single JSON value must consume
the input apart from JSON whitespace. The reader rejects raw NUL bytes and
invalid JSON or UTF-8. Output is deterministic compact JSON. This format
covers the scalar programs accepted by `verify`, including all three
resource usages and external declarations. Formatting metadata such as
source comments is not part of `Program`.

## Binary envelope

The binary format starts with `SQIR`, followed by an unsigned eight-byte
big-endian payload length and exactly that many bytes of canonical v1 text.
The payload is capped at eight MiB; the envelope is capped at eight MiB plus
12 bytes. Trailing bytes are rejected.

## Command line

```sh
seqir format --to json module.seq > module.json
seqir format --from json --to binary module.json > module.sqir
seqir format --from binary - < module.sqir
seqir analyze --cfg module.seq
```

For `format`, omitted formats default to `text`. With explicit flags the
CLI writes the selected serialization bytes exactly. The existing
`seqir format FILE` command keeps its text behavior.

`analyze --cfg` outputs JSON for each function, using zero-based join
indices in source order. The first join is the entry. `successors` and
`predecessors` include structural edges even when an endpoint is unreachable
or a branch condition is a constant. Branch successor order is yes, then
no. Parallel edges remain visible. `immediate_dominator` is null for entry
and unreachable joins. The same analysis is available as typed records
through `analyze_control_flow` in `sequentir/analysis.hpp`, or as JSON
through `control_flow_json`, with an 8 MiB output limit.

## Build

JSON uses the RapidJSON headers already vendored under
`mortarstone/Moonpie/third_party/cereal/include/cereal/external/rapidjson`.
SequentIR's existing repository-root include path is sufficient; there
is no additional library to link.
