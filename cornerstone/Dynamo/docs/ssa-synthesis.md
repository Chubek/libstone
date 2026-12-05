# Bounded SSA synthesis

The C++ entry points in [ssa_synthesis.hpp](../host/include/dynamo/ssa_synthesis.hpp)
operate on a structurally verified `SsaProgram`. A site identifies a block and
a nonempty, contiguous, half-open instruction range. Extraction accepts
`const`, `copy`, `add`, `sub` and `mul` at a single integer width under the
fixed integer SSA semantics. A window is limited to 32 instructions, four
live-ins, four live-outs and 127 expanded term nodes per value. Instructions
outside that range, including control flow, stay in place. Every use outside
the range (including phi incoming operands) makes the corresponding definition
an output. Every external reference used in the range is a typed input. Inline
constants are preserved with their widths. The path predicate is `true`: all
assignments to the live-ins are covered, even in a conditional block or loop.
The slice contains no control, effectful, trapping or partial operation.

Reinsertion accepts straight-line replacements with the same output IDs and
types. A replacement can read only the original live-ins and earlier
replacement definitions. The host checks strict improvement under the selected
cost objective, structurally verifies the resulting full program, and replays
a modular polynomial certificate for every output. The checked certificates
bind the exact expanded old and new terms to the same full-width input domain.
Replaying the transformation against a program re-extracts terms from both the
original and proposed instructions and checks the same gates. No candidate
program is returned if any of the gates fails.

Bounded enumeration works on each output in order. It enumerates unordered
operands only once for commutative arithmetic, keys canonical terms by exact
bytes, and prioritizes deterministic samples that refuted earlier terms.
Only independent replay can prove a candidate. The search policy
is a heuristic: each output uses the first independently proved cheaper
expression, and a final profitable combined replacement is required. Search
exhaustion or a missing candidate is not an optimality claim. The shared
search ledger charges term generation, samples and conservative reservations
for replay attempts, including the final checked return. A caller-owned
cache can retain one proposal. It is scoped to the immutable model instance,
typed boundary and source, grammar and budget, target costs and fixed
no-assumptions, offline replay policy. Hits repeat the reinsertion checks.

For offline proposal providers, `parse_ssa_synthesis_proposal` reads a
[`dynamo.ssa-synthesis-proposal/v1`](../interop/schemas/ssa-synthesis-proposal.schema.json)
document. Each instruction supplies `op`,
`result`, `type` and `args`; a string argument is a value ID and an integer
argument is an immediate at the instruction's type. The parser bounds the
response, requires each literal to fit its declared width, and rejects unknown
fields; the resulting instructions go through
the same reinsertion gates as generated and cached proposals. The API does
not send source to a provider or require network access.

`parse_ssa_synthesis_cost` reads a
[`dynamo.ssa-synthesis-cost/v1`](../interop/schemas/ssa-synthesis-cost.schema.json)
contract.
It names a target and chooses a strict objective from `size`,
`latency`, `throughput` and `register_pressure`. All four are nonnegative
integer weights summed over instructions in the replaced window. They are
static estimates; sums for latency, throughput and register pressure are
proxies, not scheduling or allocation results. Equality in the selected
objective is insufficient to adopt. There is no implicit measurement.
