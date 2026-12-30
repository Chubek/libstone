# Imperative extraction targets

`emit_imperative(program, target, limits)` verifies the typed computational IR
before producing canonical deterministic source. Targets are `python` (alias
`python3`), `cpp` (alias `c++`), `c`, and `rust`. Symbols are mangled
injectively, lexical names become fresh local variables, evaluation is emitted
as statements in IR order, and conditional branches remain conditional.
No source-language proof search or trusted theorem constructor is exported.

The generated source is an implementation of the erased computational IR,
not of a proof's presentation or proposition. Its meaning is conditional on
successful evaluation under the target contract. Proof identity and assumptions
belong in the ProofGen artifact metadata, not in an assertion that a particular
compiler or runtime is itself formally verified. Canonical-source replay
detects changes to the exact output but does not establish a mechanized
correspondence theorem for arbitrary target compilers.

## Exact computational profiles: Python and C++17

Supported IR: exact Nat/Int, Bool, Unit, modulo-2^64 words, pairs,
lexically capturing closures, named acyclic functions, natural recursion,
constructor values, exhaustive constructor matching, and direct structural
folds over registered datatypes. Natural subtraction saturates at zero and
overshifts produce zero. Successful arithmetic matches the mathematical IR.
Fuel and bit limits may reject otherwise valid computations; deeply nested
values/folds are bounded to prevent unbounded recursion. Resource exhaustion
is not a successful extraction result. Target runtime or allocation failures
are also not successful outcomes.

Python has no external package dependency. Call

    result = hp_entry(*args, fuel=2000000, bits=4096)

where Unit is None, Bool is bool, numbers are int (but Bool is not accepted
as a number), pairs are two-element tuples, and a constructor is
`("Datatype", "Constructor", (field0, ...))`. The external invocation
`hp_apply(closure, *args, fuel=..., bits=...)` takes a generated closure.
Invalid values raise ValueError; explicit resource exhaustion raises
HPResourceLimit. Dynamic callable objects are trusted in-process values:
forged/modified closures or a malicious host are not part of the proof
correspondence contract.

For C++17 add the Firestone source or installed header include directory
to the compiler's include search. Include the generated source as a
header in a consumer, or compile with the consumer. Public entry:

    hp::Value hp_entry(const hp::Vec& args,
                       std::size_t fuel=2000000,
                       std::size_t bits=4096);

Values use `hp::Value::unit()`, `boolean(bool)`,
`integer(hp::Int)`, `pair(a,b)`, and `data(name,ctor,fields)`.
The number type is Firestone's actual arbitrary-precision BigInt.
`hp_apply(f,args,fuel,bits)` invokes generated closures. Public arguments
and results are type checked; failures throw exceptions. Generated closure
values are trusted runtime objects, not a sandbox or plugin interface.
One generated module per translation unit is supported (the fixed exported
runtime/entry API names are not module-qualified).

## Checked bounded profiles: C11 and Rust 2021

These targets deliberately reject unsupported residual function-valued
expressions, arbitrary datatypes, and constructors/matches/folds. Direct
lambda application and direct-lambda NatRec steps are lowered to local blocks
or loops. Pairs are concrete C structs or Rust tuples, including nested
pairs; all other supported types have scalar representations.

| IR type | C11 | Rust |
|---|---|---|
| Unit | uint8_t (must be zero) | () |
| Bool | bool | bool |
| Int | int64_t | i64 |
| Nat | uint64_t | u64 |
| BV64 | uint64_t | u64 |

Int/Nat literals outside the representable ranges are rejected during
emission. Arithmetic overflow at runtime is explicit non-success; C checks
before signed arithmetic, and Rust uses checked arithmetic. Neither target
pretends an overflowing machine result equals an unbounded Nat/Int result.
BV64 wrapping is deliberate; Nat subtraction saturates. Shift counts are
checked before shifting. Fuel bounds loop execution and expression steps.

C emits:

    hp_status hp_entry(/* typed parameters */, result_type *out);
    hp_status hp_entry_with_fuel(/* typed parameters */,
                                result_type *out, uint64_t fuel);

A result pointer is required; the caller must supply valid aligned storage.
Only HP_OK writes the output. Other statuses: HP_OVERFLOW,
HP_INVALID_ARGUMENT, and HP_RESOURCE_LIMIT. This is a checked partial
realization of the unbounded computational interpretation; an absence of
overflow for a particular input domain needs its own proof.

Rust emits:

    pub fn hp_entry(/* typed parameters */) -> Result<ResultType,HpError>
    pub fn hp_entry_with_fuel(/* typed parameters */, fuel: u64)
        -> Result<ResultType,HpError>

HpError distinguishes Overflow, InvalidArgument and ResourceLimit.
Rust source uses its normal standard library and does not contain unsafe
code. Compile it as a module or standalone source with a caller.

## Reproducible tests

From the repository root:

    c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
        cornerstone/Henpeck/Tests/proofgen/imperative.cpp -o /tmp/hp-imp
    /tmp/hp-imp
    python3 cornerstone/Henpeck/Tests/proofgen/imperative_targets.py \
        /tmp/hp-imp firestone

The runner generates actual source and exercises Python, C with UBSan,
C++17 with Firestone BigInt, and Rust when rustc is available; absent
native compilers are explicitly reported as skips. It checks natural
recursion, arithmetic, wrapping word shifts, checked overflow and fuel,
output nonmutation on C failure, and exact arithmetic/recursive ADT folds
for Python and C++.
