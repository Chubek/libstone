# YASS language v0.1

UTF-8 ASCII subset, newline-delimited, case-sensitive. Each line ends with
LF or CRLF; the final `end` must have a newline. Whitespace between tokens
may include spaces or tabs. Blank lines, comments and unknown declarations
are not accepted. The full input is parsed by NeoTMG, then checked by the
semantic layer. The source cap is 64 KiB.

```ebnf
profile = "synthesizer" identifier newline (word | joint) ;
word = "domain" "cli_word" newline
       "width" nat newline "arity" nat newline
       bounds architecture { production | requirement } "end" newline ;
joint = "domain" "joint_sygus" newline
        bounds architecture { "sygus" sygus-line newline | requirement | expansion } "end" newline ;
bounds = "height" nat newline "limit" nat newline ;
architecture = "arch" identifier newline ;
production = ("operator" identifier | "constant" nat) newline ;
requirement = "requires" ("sdk" | "tourchstone" component) name version newline ;
expansion = "expand" "ccamr" newline ;
utility = "utility" identifier newline
          example { example } [ contract ] "end" newline ;
example = "example" nat { nat } newline ;
contract = "contract" token { token } newline ;
```

Identifier begins with an ASCII alphabetic character or underscore,
followed by at most 63 alphanumeric/underscore characters. `all`,
`GNUmakefile`, `makefile`, `Makefile`, and `SHA256SUMS` are reserved artifact names.
Numeric tokens are unsigned decimal; extra characters or out-of-range
values are errors.

| Field | Constraints |
|---|---|
| width | 8, 16, 32 |
| arity | 1–4 |
| height | 1–3 inclusive |
| limit | 1–20,000, entire compiled frontier/product must fit |
| arch | portable, amd64, aarch64, riscv64 (joint requires portable) |
| constants | up to 16 distinct values within word width |
| examples | 1–32 unique argument tuples |
| contract | postfix tokens, at most 64 values/operators |
| joint | up to 8 targets, 8 parameters per target, Bool/BV1–32 |

Operators for cli_word:

| Operator | Arity | Meaning |
|---|---:|---|
| add | 2 | modular addition |
| sub | 2 | modular subtraction |
| mul | 2 | modular multiplication |
| and | 2 | bitwise and |
| or | 2 | bitwise or |
| xor | 2 | bitwise xor |
| not | 1 | bitwise complement |
| neg | 1 | modular negation |
| shl | 2 | logical left shift, truncated to the word width |
| lshr | 2 | logical right shift, zero-filled |

Both shifts return zero when the unsigned shift count is at least the word
width. Contracts may use all word operations, including operations excluded
from the synthesis grammar. This separation allows teaching a desired
operation through a restricted basis. A contract is a relation of the
form `forall args. candidate(args) = postfix-expression(args)` under
unsigned word semantics. Contradictory samples are rejected. A formula
whose proof search exceeds the limits is never declared correct.

For joint_sygus, each `sygus` line carries a line of a complete joint SyGuS
program with explicit synth-fun grammars and constraints. The seed program
selects a domain, while new complete SyGuS problems may change constraints
and declared inputs while retaining exactly the frozen domain. Only the
Bool/QF_BV fragment that both the Henpeck and SMTLIB2 implementations
accept is supported; assumptions must be satisfiable. See Henpeck's
Algorithms/Synthesis documentation for grammar form and typed operators.

See [profile extensions](extensions.md) for SDK and Tourchstone version pins
and CCAMR expansion.

## Negative cases and limits

Over-limit grammars are rejected before creating the output directory.
Unknown domain, missing fields, wrong example arity, overflow, unknown
operator, contract stack underflow/non-singleton result, inconsistent
samples, unsatisfiable assumptions, and no certified candidate all fail
closed. Candidate search is bounded; failure does not certify that the
desired program is impossible in a larger grammar. C source is emitted
only for the cli_word domain; the generic joint domain exports checked
terms and evidence.
