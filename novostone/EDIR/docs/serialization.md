# EDIR/1 profile interchange and composition

The serialization API lives in `<edir/serialization.hpp>`; profile overlays
and registries in `<edir/profile.hpp>`. Both headers depend only on EDIR's
model API and the C++ standard library. The implementation uses vendored
nlohmann/json privately.

## JSON schema (version 1)

A profile is a single strict UTF-8 JSON object, not executable configuration.
Unknown fields at any level, duplicate keys (including nested keys), trailing
documents, comments, raw NUL and NUL in model strings are rejected. Numeric
fields consume only exact decimal integers (JSON integer tokens or decimal
strings where indicated); never a floating-point conversion. Bit masks and
fixed wire bytes are even-length hexadecimal strings without a prefix.

For example, the following profile encodes one nibble instruction and one
variable-length ULEB128 instruction. It is an artificial example, not a
claim about an external ISA.

```json
{
  "version": 1,
  "name": "demo",
  "architecture": "demo",
  "byte_order": "little",
  "max_bytes": 16,
  "modes": ["default"],
  "default_mode": "default",
  "forms": [
    {
      "id": "nibble.u4",
      "mnemonic": "nibble",
      "fixed": "a0",
      "mask": "f0",
      "operands": [
        {
          "name": "value",
          "kind": "immediate",
          "encoding": "bits",
          "width": 4,
          "slices": [{"wire_bit": 0, "width": 4, "value_bit": 0}]
        }
      ]
    },
    {
      "id": "leb.u64",
      "mnemonic": "leb",
      "fixed": "b0",
      "mask": "ff",
      "operands": [
        {"name": "value", "kind": "immediate", "encoding": "uleb", "width": 64}
      ]
    }
  ]
}
```

Required fields are marked **R**; all other fields may be omitted and then
receive the C++ model defaults. Canonical serialization emits every field of
a profile even when default-valued. It preserves array/declaration order and
sorts object keys lexicographically.

| Profile fields | Type / default |
|---|---|
| version **R** | integer, exactly 1 |
| name **R**, architecture **R** | strings |
| byte_order | little or big, default little |
| max_bytes | uint16, default 16; model caps at 256 |
| modes | string array (empty = no machine-mode discriminator) |
| default_mode | string, empty |
| features | Feature object array |
| default_features | feature-name array |
| registers | Register object array |
| forms **R** | Form object array |
| length_rules | LengthRule array; default empty |

| Feature / Register fields | Type |
|---|---|
| Feature.name **R** | string |
| Feature.implies, conflicts | feature-name arrays |
| Register.name **R**, bank **R** | strings |
| Register.encoding **R** | uint64 decimal string or integer |
| Register.bits **R** | uint16 |
| Register.aliases | string array |

| Form fields | Type / default |
|---|---|
| id **R**, mnemonic **R** | strings |
| availability | codec, external, metadata_only; default codec |
| fixed, mask | hex string, both **R** for executable codec forms; otherwise empty |
| operands | Operand array |
| modes, requires_features, excludes_features | string arrays |
| priority, canonical_rank | int32, default 0 |
| alias_of, syntax, provenance | strings |
| effects | string array |
| external_codec, unavailable_reason | strings; model requires reason for unavailable form, named provider for external form |

| Operand fields | Type / default |
|---|---|
| name **R** | string |
| kind | reg, immediate, relative, memory_component, selector; default immediate |
| encoding | bits, uleb, sleb; default bits |
| leb_policy | canonical, padded; default canonical (LEB only) |
| width **R** | uint8, model requires 1..64 |
| is_signed | Boolean, default false |
| scale | uint64 decimal string or integer, default 1 |
| slices | Slice array |
| constant | uint64 decimal string or integer, or null |
| allowed, excluded | uint64 decimal strings or integers (arrays) |
| register_bank | string |
| relocation | Relocation object or null |

LengthRule fields are all required: `fixed` and `mask` hexadecimal strings,
and `length` (uint16, zero declares unsupported). Rules are optional; the
canonical writer omits an empty `length_rules` array and default
`leb_policy: canonical` to preserve byte-for-byte legacy interchange.
A profile overlay may replace the whole classifier array with `length_rules`;
absence inherits its base, and an explicitly empty array removes the rules.

Slice fields are all required: `wire_bit` (uint16), `width` and
`value_bit` (uint8). The coordinate convention is **wire bit 0 = least
significant bit of the first byte**, even for big-endian architectures.

Relocation fields: `kind` required string, `pc_relative` Boolean
(default false), `use_instruction_end` Boolean (false), `pc_bias` int64
decimal string or integer (0).

The reader accepts decimal strings for *all* integer fields; canonical output
uses decimal strings specifically for full-width unsigned encodings, operand
scales, constant/allowed/excluded values and signed 64-bit relocation biases,
avoiding loss through JSON consumers whose number type is IEEE binary64.
Negative logical operand values are passed as their sign-extended two's
complement uint64 values, respecting the model API. For example, signed
logical -1 appears as `"18446744073709551615"`. No negative JSON token is
accepted in a uint64 field. The model validator enforces physical bit coverage,
register domains, semantic constraints, feature predicates and all cross-field
relationships after schema conversion. Warnings are permitted; any error
rejects the whole profile before publication.

## Binary container

EDIR/1 is deliberately portable rather than a dump of executable structures
or pointers. The 24-byte header is:

| Offset | Bytes | Meaning |
|---:|---:|---|
| 0 | 8 | `45 44 49 52 0d 0a 1a 0a` (EDIR magic) |
| 8 | 4 | version, unsigned little-endian, currently 1 |
| 12 | 8 | payload length, unsigned little-endian |
| 20 | 4 | CRC-32C / Castagnoli of the payload, little-endian |
| 24 | length | exact compact canonical profile JSON UTF-8 |

There is no padding, host byte order dependency, trailing data, implicit code
execution, or feature/provider activation. CRC-32C detects accidental
corruption, **not authenticity**. The reflected polynomial is 0x82f63b78,
initial/final XOR 0xffffffff. The check vector `123456789` yields
0xe3069283. A decoder rejects unsupported versions, incomplete headers,
length/CRC mismatch, noncanonical payloads, and invalid embedded profiles.
Canonical binary reserialization is byte-identical.

```cpp
auto p = edir::load_profile("demo.json");
auto bytes = edir::to_binary(p);
auto again = edir::from_binary(bytes);
edir::save_profile("demo.edir", again, true);
```

`load_profile` detects the binary magic or reads JSON. The default parser
limits are 8 MiB input, depth 64, 500,000 parse events (including keys and
container events); adjustable ceilings are 64 MiB, depth 256 and 2,000,000
events. The binary limit includes its header. Strings are bounded at 65,536
bytes before model-level stricter field limits. The serializer has a 64 MiB
hard output cap; a caller reading a larger-than-default document must raise
the parser limits explicitly. `save_profile` validates and generates the full
output before opening the destination; operating-system write errors are not
claimed to be transactional.

## Profile overlays and registry

Profiles are materialized immutable values in a registry. A derived profile
inherits architecture, byte order, modes, features, defaults, registers and
forms. Its own distinct name is required. The overlay contains explicit
changes, not implicit shadowing. Identity is case-sensitive and exact:

- mode and feature name;
- register pair (bank, name);
- form ID (not mnemonic).

Supported overlay fields: version (required, 1), name (required), optional
max_bytes/default_mode/default_features, add_modes/remove_modes, add_features/
replace_features/remove_features, add_registers/replace_registers/
remove_registers, add_forms/replace_forms/remove_forms. Removing a register
takes `{"bank":"gpr","name":"x1"}`; other removals are identity strings. Added
and replaced records use the full corresponding profile record schema.
Replacement preserves its original order, removal preserves order of
retained records, and addition appends in listed order. An omitted default
inherits; an explicit empty array clears default features. Multiple edits to
the same identity, addition of an existing identity, and replacement/removal
of a nonexisting identity fail. Changes must be consistent as a complete
derived profile (e.g. references to removed features must disappear).

```cpp
edir::ProfileRegistry registry;
registry.add(edir::load_profile("demo.json"));
auto changes = edir::overlay_from_json(R"({
  "version":1,"name":"demo.plus",
  "add_features":[{"name":"plus"}],
  "default_features":["plus"],
  "add_forms":[{"id":"nop","mnemonic":"nop","fixed":"ff","mask":"ff",
                "requires_features":["plus"]}]
})");
registry.add_derived("demo", changes);
auto derived = registry.at("demo.plus");
```

The overlay reader checks its schema; its semantic validity necessarily depends
on the selected base. Both direct derivation and registry insertion validate
before publishing. An unsuccessful edit leaves the prior registry untouched.
Only existing bases can be referenced, so there is no unresolved inheritance
or cycle. No base-profile file lookup, automatic import, foreign provider
execution or script evaluation is performed.
