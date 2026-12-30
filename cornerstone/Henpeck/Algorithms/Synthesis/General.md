# General synthesis SDK

See [Advanced synthesis](Advanced.md) for recursive FHI1 synthesis,
portable nonlinear cost programs, native schedules, progressive search and
checked machine-code generation.

The original scalar CEGIS API and CLI keep their existing behavior. The
general SDK adds bounded synthesis over typed HOL terms, joint targets,
strategies, replayable cost evidence, and reusable synthesizer generation.
All proof authority remains with Firestone LibProof.

## Interfaces

| Header | Interface |
| --- | --- |
| General.hpp | Domain, Target, Category, Rule, Hole, Plan, Problem, Call, Cost, Strategy, solve, replay |
| JointSygus.hpp | Scalar multi-function SyGuS frontend and scalar grammar adapter |
| Witness.hpp | Root-rule inverse-semantics candidate provider and inverse-relation proof checker |
| SemanticModels.hpp | HOL encodings of records, variants, folds, state transformers and relational effects |
| GeneralWire.hpp | HGP1 plan, HGE1 evidence, C++17 factory emission, translation-model validation |
| EvidenceWire.hpp | HSE1 scalar exhaustion and minimum-height evidence |
| DSLGen.hpp | Direct-result and function-template materialization |

A grammar rule is a typed HOL template with zero or more holes. Each hole is
a free variable associated with a typed category. Rules can use declared
constants, lambda terms, applications, and any term admitted by the theory.
Repeated occurrences of a hole receive the same term. Holes, formal parameters,
category types, result types, and constant declarations are checked before
enumeration. This provides an operator SDK without adding new kernel rules.

A domain contains an ordered list of targets. Each target has its own grammar
and formal parameters. Dynamic problems have input variables, ordered calls,
and a HOL judgment. Applications of different targets may be nested or coupled
by constraints. Calls cannot reference later calls. The engine simultaneously
substitutes actual arguments into each candidate body and reconstructs the
exact original judgment. Only independent kernel replay admits solutions.

## Command line

From the Henpeck directory:

    henpeck synth-joint --height 2 --out joint Stdlib/JointSynthesis.sl
    henpeck synth-joint-replay --height 2 Stdlib/JointSynthesis.sl joint/evidence.hge
    henpeck synth --height 3 --out scalar Stdlib/Synthesis.sl
    henpeck synth-replay Stdlib/Synthesis.sl scalar/exhaustion.hse

The joint frontend accepts multiple explicit scalar synth-fun declarations
using the same grammar forms and scalar operator profile as the existing
SyGuS frontend. Constraints can call multiple targets and nest calls.
Every target must be used. The output bundle includes a plan, portable
evidence, theory, candidate proof when available, and a generated C++ header.
The replay commands require the original source. Joint replay also requires
the original derivation height and uses the CLI's default AST node cost.
The original scalar command will now emit an HSE1 file when checked
exhaustion/minimum-height evidence exists, including certified infeasibility.

The SDK also accepts non-scalar terms. The textual joint frontend does not
parse arbitrary HOL definitions or named types; construct the typed Domain
directly in C++ for those.

## Embedding and specialization

    #include <Algorithms/Synthesis/JointSygus.hpp>
    #include <Algorithms/Synthesis/GeneralWire.hpp>

    namespace g = henpeck::algorithms::synthesis::general;
    namespace p = Firestone::proof;

    auto task = g::parse_joint_sygus(source);
    g::Plan plan(p::Theory{}, task.domain, 2);
    g::Cost cost;
    cost.weights[p::Op::Not] = 3;
    auto answer = g::solve(plan, task.problem, cost);
    if (answer.evidence.candidate) {
        auto check = g::replay(plan, task.problem, cost, answer.evidence);
        // Inspect check.status before using the evidence.
    }

The plan computes and retains domain-specific bounded frontiers independently
of dynamic specifications. It can be reused with other problems having the
same target signatures. The portable HGP1 format stores the original typed
rules and theory, and a loader revalidates/rebuilds the frontier. The generated
header creates the plan once on first use and can be compiled into an
application. For example, the CLI output's `hp_synth_generated::plan()`
returns a const reference usable with `solve`. The emitted factory targets
the installed Henpeck headers. This specializes grammar analysis and bounded
enumeration; it is not native code generation for arbitrary search strategies.

General plan bounds count derivation layers, including aliases. This differs
from the older scalar height metric (which counts aliases as zero). The
frontier stores unique expanded HOL terms; derivations of the same term are
equivalent for this SDK. The plan is bounded independently of a dynamic query.

## Strategies and witnesses

A strategy contains ordered witness providers, proof tactics, a counterexample
oracle, a candidate ordering, an optimization flag and a candidate tuple cap.
Providers can implement backward deduction, component selection or search
heuristics. The root-rule adapter applies an inverse function to obtain child
tuples and combines them with other target frontiers. All proposed candidates
must belong to the compiled grammar. Witness providers prioritize candidates;
they never eliminate alternatives. The inverse-relation checker independently
verifies the supplied HOL theorem asserting that a relation equals the graph
of an operator. This establishes that relation's soundness and completeness
relative to the operator; it does not establish a native callback's adequacy.

The engine enumerates a bounded Cartesian product of target frontiers, orders
it by cost or term ordering, promotes witness hints, reuses verified
counterexamples, and runs an ordered verifier portfolio. By default it
tries the bounded Headstone model search on normalized Bool/BV judgments
and its witness-only Bool/Int scalar fragment
after sampling and before finite reflection. A supplied `Strategy::counterexample`
replaces Headstone. A model must pass exact source evaluation before it
can contribute a refutation; only a replayed refutation table can establish
bounded infeasibility or optimality. A rejected or unknown
proof is not evidence that a candidate is incorrect. Native callbacks are
trusted for process safety and must honor resource limits; no sandbox is
provided. Non-scalar inputs can be proven with HOL tactics but are not assigned
invented values by the scalar counterexample evaluator.

## Cost and portable evidence

Cost is a nonnegative weighted sum over expanded HOL term nodes, with explicit
weights for operators and constants. A bounded optimum requires a valid proof
for the selected tuple and a checked counterexample for every strictly cheaper
tuple in the bounded domain. Bounded infeasibility requires every tuple to
be refuted. Equal-cost alternatives need not be refuted. If an unknown
candidate is cheaper, the successful solution has no optimality claim.
A resource limit can leave an already replayed candidate without a cost claim.

The independent replay reconstructs all bounded tuples from the validated
plan, tests the exact original judgment at every counterexample, and replays
the candidate certificate with the caller's policy. HGE1 and HSE1 store
canonical proof/witness tables with bounded decoding, duplicate rejection and
trailing-data rejection. The original domain, problem, height and cost model
must be supplied by the verifier. These wire records do not become HOL
theorems of optimality. In particular HGE1 has no global unbounded optimum
or whole-language infeasibility claim.

## Semantic models and backends

SemanticModels.hpp provides typed Church encodings at a specified eliminator
result type, finite sequence folds, sequential composition of state
transformers, and composition of relational effects through an existential
intermediate state. These are ordinary HOL terms. They do not introduce
recursive datatypes, polymorphic elimination, general recursion, or a POSIX
operational semantics.

The DSLGen materializer now transports a checked scalar function-template
proof through a constructor definition, including nested applications and
permuted/compound arguments. Existing DSLGen Bool/Int/Nat restrictions remain.

The translation-model checker accepts a proven source candidate and a HOL
model of each target artifact, checks the exact unconditional equality of
the source and translated function bodies, and replays the equality proofs.
A backend still needs to justify that its actual bytes implement the supplied
model (including target integer overflow, memory, I/O and other effects).
This API does not claim that arbitrary compiled native code is verified.

## Validation

Tests/synthesis_general.cpp covers coupled and nested calls, custom operators
over a named sort, typed encodings and state/effect composition, cost proof
replay, root witnesses and invalid oracle hints, tampered evidence, translation
model equality, original scalar wire evidence, nested DSLGen materialization,
and bounded infeasibility replay with a BV65 model outside the sample domain.

    g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I. -I../../firestone \
        -I../../headstone/SMTLIB2/include Tests/synthesis_general.cpp -o /tmp/opencode/henpeck-general
    /tmp/opencode/henpeck-general

The CMake test suite registers both this test and a joint CLI example.

## Advanced profiles and remaining research

The advanced SDK now implements a separate recursive FHI1 grammar search,
a portable nonlinear cost program and native objective interface, native
ordinal schedule emission, progressive bounded search, and an independently
decoded x86-64 BV64 machine-code profile. See [Advanced synthesis](Advanced.md)
for exact supported operations and trust boundaries. Complete unrestricted
synthesis, general recursion and effects, automatic specialization of
arbitrary native algorithms and verified arbitrary machine instructions
remain outside these implementations.
