# IDLGen and NeoIDL/1

From cornerstone/NeoTMG run the following.

    bin/neotmg idl webidl examples/math.neo
    bin/neotmg idl bus examples/math.neo --spec examples/extensions/custom.json
    bin/neotmg idl wit examples/sensor.lines --plugin examples/extensions/LineIDL.pl --frontend lines
    bin/neotmg idl json examples/math.neo -o model.json
    bin/neotmg run model.json sum 21 21

## Source grammar

    source  = "module" name ";" {record | method}
    record  = "record" name "{" {name ":" type ";"} "}" [";"]
    method  = "fn" name "(" [arg {"," arg}] ")" ":" type (";" | body)
    arg     = name ":" type
    body    = "{" {name ":" | instruction ";"} "}"
    value   = name | decimal-natural

Names are ASCII identifiers. Double slash starts a line comment. Types are
i32, i64, u32, u64, bool, f32, f64, string, bytes and named records.
Forward record references are resolved during validation. An interface
method ending in a semicolon declares a signature for a host to implement.
A method with a body runs under NeoTMG. Bodies currently take integer
arguments and produce an integer. The execution domain is natural numbers.
Wire types describe interoperability. The VM does not truncate to wire
width or marshal calls. Check bounds at the host boundary.

## Execution

Registers are local to an invocation, initially zero except for positional
arguments bound by name. Operands named V may be registers or decimal
natural numbers. R is a writable register and L is a method-local label.
The final instruction must be a return. Labels compile to zero-based
instruction offsets.

| Instruction | Effect |
| --- | --- |
| set R, V | Copy V into R |
| inc R | Increment R |
| dec R, L | Jump to L if R is zero, otherwise decrement and continue |
| goto L | Jump unconditionally |
| add R, V | Add V into R |
| mul R, V | Multiply R by V |
| require V | Reject the invocation when V is zero |
| return V | Return V and stop |

The computation model is a counter machine. Two arbitrary-precision
registers together with inc, dec with a zero branch, and goto can directly
encode a universal two-counter machine. For a conditional decrement with
distinct zero and nonzero successors, put a goto to the nonzero successor
immediately after dec. A halt becomes return. The default CLI allowance is
one million VM instructions. Use --steps 0 for unbounded VM steps on
trusted input. Physical resources are always finite.

    module Counting;
    fn sum(a: u64, b: u64): u64 {
      loop: dec b, done;
      inc a;
      goto loop;
      done: return a;
    }

The command "bin/neotmg run FILE sum 4 5" returns 9. The executable model
is the JSON object after @NeoIDL/1 in a single comment or the entire
document in JSON mode. This is a carrier format. The runtime validates
and interprets the model, not the surrounding WebIDL or WIT text.

## Profiles

| Name | Output |
| --- | --- |
| webidl | Dictionaries, required fields and interface operations |
| wit | Package, kebab-case interface, records and functions |
| proto3 | Messages, ordered field numbers, RPC request and response wrappers |
| contract | NeoTMG contract notation with nonzero requirements |
| typescript | TypeScript interfaces, bigint for 64-bit integers |
| json | Lossless machine-readable model |

Field numbers follow declaration order. Preserve field order for wire
compatibility. The contract renderer lists require instructions as
conditions. Place requirements on input registers at entry when using this
profile so their textual meaning matches execution.

## Describe another IDL

Copy specs/webidl.json and change its name. Load it with --spec FILE.
See examples/extensions/custom.json for a complete custom bus dialect.
A profile contains a name, types map and five text templates. Literal
braces are preserved unless they enclose a single placeholder name.
Unknown placeholders fail generation.

| Template | Available placeholders |
| --- | --- |
| document | module, records, methods, requests |
| record | module, name, fields |
| field and arg | name, type, index (one-based) |
| method and optional request | module, name, type, args, conditions |

Optional keys are comment (line prefix), field_sep, arg_sep, case
("kebab" for WIT conventions) and request. Unmapped types keep their name.
For a language without line comments use --plain and keep a JSON companion.
For procedural rendering or a different input syntax use the SDK.

The JSON model contains name, records and methods. Records contain name
and fields. Methods contain name, args, type and optional code. Fields
and arguments contain name and type. Each instruction is an array starting
with an opcode, followed by its operands. For example ["dec","b",3]
branches to instruction 3 when b is zero. The JSON frontend accepts the
same representation the json generator writes.
