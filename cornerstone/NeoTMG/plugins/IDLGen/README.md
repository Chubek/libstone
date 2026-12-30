# IDLGen and NeoIDL/1

From cornerstone/NeoTMG run the following.

    bin/neotmg idl webidl examples/math.neo
    bin/neotmg idl bus examples/math.neo --spec examples/extensions/custom.json
    bin/neotmg idl wit examples/sensor.lines --plugin examples/extensions/LineIDL.pl --frontend lines
    bin/neotmg idl json examples/math.neo -o model.json
    bin/neotmg run model.json sum 21 21

## Source grammar

    source  = "module" name ";" {record | method}
    record  = "record" name "{" {field ";"} "}" [";"]
    method  = "fn" name "(" [field {"," field}] ")" ":" type (";" | body)
    field   = name ":" type ["=" decimal-field-id]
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

Protobuf field and argument numbers can be declared explicitly; for example
`record Point { x:i32=17; y:i32=3; }`. Explicit numbers are stable across
reordering. Unnumbered fields receive unused positive numbers in declaration
order, skipping explicitly assigned IDs and protobuf's reserved interval
19000..19999. All IDs are unique within their record or request and lie in
1..536870911. Use explicit numbers for published interfaces. The JSON
model preserves optional `id` members on field and argument objects.

Target-specific validation checks emitted-name collisions, mapped primitive
names, generated wrapper names, and recursive by-value records. WIT,
WebIDL required dictionaries and the contract struct notation reject
direct or indirect required recursion. TypeScript and protobuf can emit
recursive schemas. Protobuf message references are qualified with a leading
dot, so e.g. a NeoIDL record named `int32` cannot silently resolve as the
scalar. User-defined types cannot be overwritten by a profile's primitive
mapping. The built-in TypeScript and WebIDL profiles reject reserved
declaration names. The model remains a restricted common IDL; native target
toolchains should still validate generated files.

The contract renderer emits only the contiguous entry prefix of `require`
instructions referring to input arguments or natural literals, before
any mutation or control transfer. Later checks remain executable runtime
requirements, not claimed interface-level preconditions.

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
| field and arg | name, type, index/id (effective stable number), ordinal (one-based position) |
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


## Typed invocation and compatibility

The historical `NeoTMG::IDL::run` and `bin/neotmg run` stay deliberately
unbounded-natural counter machines. Runtime integer values can exceed a wire
type width, and negative input is outside their domain. The separate wire
boundary validates named record values, method arguments, and results.
Integers are canonical decimal strings (including the full i64 and u64
ranges); booleans are JSON boolean values, bytes are arrays of 0..255,
strings are Unicode text, floats are finite values with f32 rounded to
its actual precision, and records are objects with exactly the required
members. The validator rejects cyclic host objects, excessive nesting and
out-of-range values. A recursive protobuf/TypeScript schema can be emitted,
but a strictly required recursive record has no finite canonical wire value.
Optional fields and target-specific binary encodings are not implemented.

```perl
use NeoTMG::IDL;
use NeoTMG::IDL::Wire;
my $model = NeoTMG::IDL::read_model(NeoTMG::read_file('math.json'));
my $args = NeoTMG::IDL::Wire::marshal_args($model,'sum',{a=>'40',b=>'2'});
my $answer = NeoTMG::IDL::Wire::invoke($model,'sum',$args,100);
my $result = NeoTMG::IDL::Wire::marshal_result($model,'sum',$answer);
# For declarations with no body, marshal_args / marshal_result can be used
# around an independent host implementation.
```

`invoke` refuses negative counter inputs explicitly even when valid on
a signed wire. The result is checked against its declared wire type, so
factorial(25) in the legacy VM still works, while a u64-typed checked
invocation rejects its overflowing result instead of truncating it.

CLI and pipelines:

```sh
bin/neotmg idl json examples/math.neo -o math.json
bin/neotmg pipe math.json --pass 'idl-wire:sum:{"a":"40","b":"2"}'
bin/neotmg pipe revised.json --pass 'idl-compat:math.json' -o checked.json
```

The `idl-wire` pass takes a method plus JSON positional array or named
object and emits JSON. `idl-compat` passes the artifact through only when
the new interface conservatively preserves all old declarations, method
result types, member names, declared types and effective field IDs; new
required members are rejected too. It is not a complete target-specific
ABI checker. The same checker is exposed as
`NeoTMG::IDL::Wire::compatibility($old,$new)`, returning an array of
human-readable incompatibilities. Explicitly numbered field reordering is
wire-compatible but may affect positional SDK clients.

`idl-ir` can read either a JSON model or an encoded `@NeoIDL/1` document.
`idl-<profile>` validators are registered alongside declarative profiles.
The base validator checks model structure, names, references and instruction
shapes before evaluating anything, but permits extra metadata for external
frontends. These APIs validate canonical values, not serialized protobuf
or WIT binaries; integration with a specific transport still needs its
codec or generated bindings.

## KernIR native IDL

The built-in `krnidl` pass accepts a KernIR-derived `KrnIDL-input/1` JSON
descriptor and emits versioned `KrnIDL/1`. Native types and declarations are
retained independently of portable wire types. Only supported scalar
signatures are projected through the genuine NeoIDL validator; all others
are recorded in `portable_excluded`. No pointer ownership or marshaling
contract is inferred. The `krnidl-portable` pass checks the descriptor digest
and returns the validated NeoIDL projection for `idlgen:wit` or
`idlgen:proto3`, for example:

KrnIDL/1 does not describe floating-point width or representation, so C
`float` and `double` are excluded from the portable projection. DynIDL's
typed invocation also rejects them until the ABI can be established.

```sh
bin/neotmg pipe arithmetic.krnidl.json --pass krnidl-portable --pass idlgen:wit
```
