# ProofGen word backends

`Targets/MLVM.hpp` implements two distinct targets over the checked ProofGen
IR. Both first validate the entire source program and then lower its reachable
word-valued entry expression. Their shared lowering is deliberately restricted
to total BV64 expressions, rather than silently truncating Nat and Int.

| Source construct | Support |
| --- | --- |
| Canonical BV64 literal or entry parameter | yes |
| Lexical let and acyclic direct calls | yes (bounded inlining) |
| addition, subtraction, multiplication, negation | wrapping modulo 2^64 |
| bitnot, bitand, bitor, xor | 64-bit |
| left and logical right shift | literal count 0 through 63 |
| Other numeric types, data, general recursion, branch or closure | rejected |

The MLVM entry symbol is `proofgen_entry`, with generated `a0`, `a1`,
etc. formal names and ordered `i64` fields. SSA names are generated, never
copied from untrusted input. Its JSON module uses the ILKERN convention
(`functions`, `params`, `blocks`, `instructions`, `terminator`). Constants
use the signed spelling of their 64-bit pattern, including -1 for all ones.
Because the existing ILKERN constant-folder can interpret `shr` as signed,
logical right shift is lowered to `shr` followed (for nonzero counts) by an
appropriate mask. The source verifier does not infer a runtime range for shift
counts; variable and out-of-range counts are rejected here.

`emit_mlvm(program, limits)` produces canonical MLVM JSON.
`replay_mlvm(program, json, limits)` checks exact canonical reproduction; it
is not a machine-level equality proof. Defining
`HENPECK_PROOFGEN_WITH_MLVM` and linking against MLVM::ilkern enables the
actual `ilkern.verify.ir_verifier` with operation `verify_module`.
`mlvm_linked_verifier_available()` distinguishes the SDK-enabled build from
the dependency-free emitter. The linked verifier checks SSA, phi consistency
and reachability. It does not by itself establish compilation correctness.

`emit_native(program, limits)` produces a `NativeArtifact` containing raw
native machine bytes and an HXM1 certificate (binary strings, not text).
It is a separate verified target, not a purported verification of the full
MLVM backend. The target uses the existing Henpeck x86 synthesis backend.
It translates the restricted source expression to a typed Firestone BV64
term, emits native SysV x86-64 register-only instructions, and independently
decodes the bytes to a BV64 term. LibProof checks a closed equality judgment
with no axioms; source terms and formals are reconstructed from the IR rather
than trusted from the artifact. More than six arguments, excessive register
pressure, unsupported constructs or budget exhaustion fail rather than
falling back to source output. The caller must provide the SysV x86-64 ABI
with 64-bit words; this is not Windows x64, AArch64, executable-file packaging,
or a dynamic linker.

`replay_native(program, artifact, limits)` verifies matching raw bytes,
canonical HXM1, the exact machine equality claim and the kernel verdict.
Rewriting the certificate's embedded bytes to match altered code is not
sufficient to bypass symbolic decoding. Replayed machine code is not
automatically executed. The native equality proof operates over the modeled
register-only instruction subset; the source-to-HOL translation and model's
correspondence to processor behavior remain trusted implementation boundaries,
not metatheorems proved inside Henpeck.

The test `tests/MLVM.cpp` exercises both emitters, signed literal spelling,
canonical replay, forged code/evidence, wrong source, unsupported types,
argument counts and shifts. On Linux x86-64 the test maps only its own verified
bytes W^X and compares 4096 executions with an independent unsigned C++ oracle.
The linked configuration also invokes real MLVM ILKERN rather than a mock.
