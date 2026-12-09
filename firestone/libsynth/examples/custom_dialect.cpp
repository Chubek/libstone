// A caller-owned miniature dialect built from one independent LibSynth header.
// This file owns the candidate representation, identity, cost, semantics,
// example validation, bounded search and rendering. LibSynth supplies no Expr,
// Term, evaluator, parser, renderer, solver or target language. The renderer
// prints an abstract notation belonging to this example; it never emits C++ or
// other host-language source.
#include "common.hpp"

#include <cstddef>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace synth = libstone::firestone::synth;

namespace custom_dialect {

// The entire object language: LoadX pushes the example input, Add transforms
// the top of the stack by a caller-chosen immediate.
enum class Op { LoadX, Add };

struct Instruction {
    Op op;
    long long immediate = 0;
};

struct Candidate {
    std::vector<Instruction> program;
};

struct Row {
    long long input;
    long long output;
};

constexpr long long domain_limit = 1'000'000;

// Caller-owned interpreter. Ill-formed programs and values outside this
// example's finite arithmetic domain are undecided, not silently accepted.
std::optional<long long> evaluate(const Candidate& candidate, long long input) {
    std::optional<long long> stack;
    for (const Instruction& instruction : candidate.program) {
        switch (instruction.op) {
        case Op::LoadX:
            if (stack || input < -domain_limit || input > domain_limit) {
                return std::nullopt;
            }
            stack = input;
            break;
        case Op::Add:
            if (!stack) return std::nullopt;
            {
                const long long result = *stack + instruction.immediate;
                if (result < -domain_limit || result > domain_limit) {
                    return std::nullopt;
                }
                stack = result;
            }
            break;
        }
    }
    return stack;
}

// Caller-owned bounded verifier. Acceptance over these three rows is a finite
// observation, not a universal proof.
synth::Verification agrees(const Candidate& candidate, const Row& row) {
    const auto result = evaluate(candidate, row.input);
    if (!result) return synth::Verification::Undecided;
    return *result == row.output ? synth::Verification::Accepted
                                 : synth::Verification::Refuted;
}

// Caller-owned abstract printer. It is deliberately not a source-code emitter.
std::string render(const Candidate& candidate) {
    std::string text = "(prog";
    for (const Instruction& instruction : candidate.program) {
        switch (instruction.op) {
        case Op::LoadX:
            text += " (load x)";
            break;
        case Op::Add:
            text += " (add " + std::to_string(instruction.immediate) + ")";
            break;
        }
    }
    return text + ")";
}

std::size_t cost(const Candidate& candidate) noexcept {
    return candidate.program.size();
}

// Explicit identity policies; no std::hash or operator== is assumed.
struct CandidateHash {
    std::size_t operator()(const Candidate& candidate) const noexcept {
        std::size_t value = 17;
        for (const Instruction& instruction : candidate.program) {
            value = value * 31 + static_cast<std::size_t>(instruction.op);
            value = value * 31 +
                    static_cast<std::size_t>(
                        static_cast<unsigned long long>(instruction.immediate));
        }
        return value;
    }
};

struct CandidateEqual {
    bool operator()(const Candidate& lhs, const Candidate& rhs) const noexcept {
        if (lhs.program.size() != rhs.program.size()) return false;
        for (std::size_t i = 0; i < lhs.program.size(); ++i) {
            if (lhs.program[i].op != rhs.program[i].op ||
                lhs.program[i].immediate != rhs.program[i].immediate) {
                return false;
            }
        }
        return true;
    }
};

// An injected, deterministic clock: no hidden global clock or default deadline.
struct FixedClock {
    synth::ClockPoint operator()() const noexcept { return synth::ClockPoint{}; }
};

// Caller-owned bounded search over an explicitly supplied finite space. Every
// policy is a template argument; Budget, Meter, CandidateSet and the result
// envelope come from common.hpp. Inconclusive verdicts are never promoted.
template<class Clock, class Agrees, class Cost, class Hash, class Equal>
synth::Outcome<Candidate> find_bounded(std::span<const Candidate> candidates,
                                       std::span<const Row> rows, Clock clock,
                                       Agrees agrees, Cost cost, Hash hash,
                                       Equal equal, synth::Budget budget) {
    synth::Meter<Clock> meter(budget, clock);
    synth::CandidateSet<Candidate, Hash, Equal> seen(hash, equal);
    for (const Candidate& candidate : candidates) {
        if (!meter.consume(synth::Tick::Step)) {
            return synth::make_empty_outcome<Candidate, Clock>(
                meter, synth::Evidence::None, "step budget reached");
        }
        if (!seen.insert(candidate)) continue;
        if (!meter.consume(synth::Tick::Candidate, cost(candidate))) {
            return synth::make_empty_outcome<Candidate, Clock>(
                meter, synth::Evidence::None, "candidate budget reached");
        }
        bool accepted = true;
        for (const Row& row : rows) {
            if (!meter.consume(synth::Tick::Step) ||
                !meter.consume(synth::Tick::Work, candidate.program.size())) {
                return synth::make_empty_outcome<Candidate, Clock>(
                    meter, synth::Evidence::None, "search budget reached");
            }
            const auto answer = agrees(candidate, row);
            if (answer == synth::Verification::Refuted) {
                accepted = false;
                break;
            }
            if (answer != synth::Verification::Accepted) {
                switch (answer) {
                case synth::Verification::Undecided:
                    meter.mark(synth::SearchStatus::Unknown);
                    break;
                case synth::Verification::Unsupported:
                    meter.mark(synth::SearchStatus::Unsupported);
                    break;
                case synth::Verification::Limit:
                    meter.mark(synth::SearchStatus::Limit);
                    break;
                case synth::Verification::Error:
                    meter.mark(synth::SearchStatus::Error);
                    break;
                case synth::Verification::Cancelled:
                    meter.mark(synth::SearchStatus::Cancelled);
                    break;
                case synth::Verification::Accepted:
                case synth::Verification::Refuted:
                    meter.mark(synth::SearchStatus::Error);
                    break;
                }
                return synth::make_empty_outcome<Candidate, Clock>(
                    meter, synth::Evidence::None,
                    "verifier did not decide every supplied row");
            }
        }
        if (accepted) {
            meter.mark_found();
            return synth::make_outcome(
                meter, std::optional<Candidate>{candidate},
                synth::Evidence::Bounded, "accepted all supplied rows");
        }
    }
    meter.mark(synth::SearchStatus::Exhausted);
    return synth::make_empty_outcome<Candidate, Clock>(
        meter, synth::Evidence::None, "supplied finite space exhausted");
}

} // namespace custom_dialect

int main() {
    using custom_dialect::Candidate;
    using custom_dialect::Instruction;
    using custom_dialect::Op;
    using custom_dialect::Row;

    // A finite caller-supplied search space. Parsing, if this example needed
    // it, would also be caller-owned.
    const std::vector<Candidate> candidates{
        {{Instruction{Op::LoadX}}},
        {{Instruction{Op::LoadX}, Instruction{Op::Add, 1}}},
        {{Instruction{Op::LoadX}, Instruction{Op::Add, -1}}},
        {{Instruction{Op::LoadX}, Instruction{Op::Add, 2}}},
    };
    const std::vector<Row> rows{{2, 3}, {5, 6}, {-3, -2}};
    const auto budget = synth::Budget::bounded(64, 32, 8, 256, 0);
    const std::span<const Candidate> candidate_view(candidates.data(),
                                                    candidates.size());
    const std::span<const Row> row_view(rows.data(), rows.size());

    const auto result = custom_dialect::find_bounded(
        candidate_view, row_view, custom_dialect::FixedClock{},
        &custom_dialect::agrees, &custom_dialect::cost,
        custom_dialect::CandidateHash{}, custom_dialect::CandidateEqual{},
        budget);

    std::cout << "search=" << synth::status_name(result.status)
              << " evidence=" << synth::evidence_name(result.evidence) << '\n';
    if (result.status != synth::SearchStatus::Found || !result.candidate ||
        result.evidence != synth::Evidence::Bounded) {
        std::cerr << "bounded search did not produce a candidate with bounded evidence\n";
        return 1;
    }
    std::cout << "candidate=" << custom_dialect::render(*result.candidate) << '\n';

    // Exhausting a finite supplied space is not success and is not an
    // impossibility proof. This small space has no accepted candidate.
    const std::vector<Candidate> misses{
        {{Instruction{Op::LoadX}}},
        {{Instruction{Op::LoadX}, Instruction{Op::Add, -1}}},
    };
    const std::span<const Candidate> miss_view(misses.data(), misses.size());
    const auto exhausted = custom_dialect::find_bounded(
        miss_view, row_view, custom_dialect::FixedClock{},
        &custom_dialect::agrees, &custom_dialect::cost,
        custom_dialect::CandidateHash{}, custom_dialect::CandidateEqual{},
        budget);
    std::cout << "miss=" << synth::status_name(exhausted.status) << '\n';
    if (exhausted.status != synth::SearchStatus::Exhausted ||
        exhausted.candidate.has_value()) {
        std::cerr << "finite exhaustion was misreported as success\n";
        return 1;
    }

    // A caller verifier that cannot decide a row leaves the result Unknown;
    // a zero budget is a real Limit. Neither becomes Found.
    const std::vector<Candidate> undecided{
        {{Instruction{Op::Add, 1}}}, // no LoadX: the interpreter is undecided
    };
    const std::span<const Candidate> undecided_view(undecided.data(),
                                                    undecided.size());
    const auto unknown = custom_dialect::find_bounded(
        undecided_view, row_view, custom_dialect::FixedClock{},
        &custom_dialect::agrees, &custom_dialect::cost,
        custom_dialect::CandidateHash{}, custom_dialect::CandidateEqual{},
        budget);
    std::cout << "undecided=" << synth::status_name(unknown.status) << '\n';
    if (unknown.status != synth::SearchStatus::Unknown ||
        unknown.candidate.has_value()) {
        std::cerr << "undecided validation was misreported as success\n";
        return 1;
    }

    const auto no_work = synth::Budget::bounded(0, 0, 0, 0, 0);
    const auto limited = custom_dialect::find_bounded(
        candidate_view, row_view, custom_dialect::FixedClock{},
        &custom_dialect::agrees, &custom_dialect::cost,
        custom_dialect::CandidateHash{}, custom_dialect::CandidateEqual{},
        no_work);
    std::cout << "no-budget=" << synth::status_name(limited.status) << '\n';
    if (limited.status != synth::SearchStatus::Limit ||
        limited.candidate.has_value()) {
        std::cerr << "an exhausted budget was misreported as success\n";
        return 1;
    }
    return 0;
}
