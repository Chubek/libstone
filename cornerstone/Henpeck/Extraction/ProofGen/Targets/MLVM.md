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
Both emission and `replay_mlvm(program, json, limits)` parse the actual
JSON bytes in the fixed `proofgen.word/1` grammar and independently rebuild
the BV64 return expression from the SSA definitions. They require it to
equal the lowered source term structurally. The decoder checks arity, types,
definition-before-use, unique definitions, operand roles and the logical
right-shift mask. A nonzero-count right shift is usable as logical only
when paired with its exact low-bit mask; for a zero count the two shifts
coincide. Replay additionally checks exact canonical reproduction. This is
word-profile translation validation with a trusted source lowering and
decoder, not a proof of arbitrary MLVM optimization or execution. Defining
`HENPECK_PROOFGEN_WITH_MLVM` and linking against MLVM::ilkern enables the
actual `ilkern.verify.ir_verifier` with operation `verify_module` on the
module parsed from the emitted bytes.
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

## Checked C11 and C++17 word profiles

The `c-bv64` and `cpp-bv64` targets emit the same restricted word functions
as fully parenthesized C11 or C++17 expressions using `uint64_t`. Their
entry point is `proofgen_entry`, with C linkage in both languages.
The stated integer promotion and width conditions are part of the ABI
contract; generated source enforces them with a static assertion. Inputs
are words and do not involve allocation, I/O, or signed arithmetic.

An independent token parser translates the actual expression bytes to
BV64 HOL. Replay binds the source bytes to the certificate and checks the
exact source/model equality with Firestone LibProof. Its C/C++ model is
limited to this grammar and assumes a conforming downstream compiler.
It is not a proof about arbitrary C/C++ syntax or the compiler's machine
output. Prior ProofGen word artifacts without no-op formal uses can
still replay under the same ABI contract.

## Execution evidence

`tests/MLVM.cpp` covers type/arity/shift rejection, signed literal spelling,
wrong SSA operations, masks and definitions, and forged native artifacts.
On Linux x86-64 it maps only freshly replayed bytes W^X and compares 4,608
native calls, including a six-argument SysV entry, with unsigned C++ oracles.
The linked configuration also exercises real ILKERN structural rejection
and constant folding of a negative right shift followed by its mask. There
is no general executable MLVM backend for this profile in these tests.
`Tests/proofgen/checked_word_exec.py` compiles the word sources with
UBSan and compares 4,096 calls per language with an independent oracle.
