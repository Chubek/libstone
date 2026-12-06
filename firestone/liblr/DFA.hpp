#pragma once
#include "NFA.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace firestone::lr {

struct DFAState {
    std::array<StateId, byte_count> transitions;
    std::optional<Acceptance> acceptance;

    DFAState() { transitions.fill(no_state); }
};

struct DFAMatch {
    std::size_t length;
    Acceptance acceptance;

    friend bool operator==(const DFAMatch& a, const DFAMatch& b) {
        return a.length == b.length && a.acceptance == b.acceptance;
    }
};

struct DFAByteClasses {
    // Bytes in the same class go to exactly the same target from every
    // state, including missing transitions. Classes are numbered in order
    // of their lowest byte, which is also their representative.
    std::array<unsigned char, byte_count> index{};
    std::vector<unsigned char> representatives;
};

namespace detail {

// Refine each class by the values in one row. The original representative
// keeps its class; each other value gets one new class.
class ByteClassPartition {
    std::array<unsigned char, byte_count> index_{};
    std::array<unsigned char, byte_count> representative_{};
    std::size_t width_ = 1;

public:
    bool complete() const { return width_ == byte_count; }

    template<class Target>
    void refine(Target target) {
        using Value = decltype(target(0));
        std::map<std::pair<unsigned char, Value>, unsigned char> splits;
        for (std::size_t byte = 0; byte < byte_count; ++byte) {
            const auto cls = index_[byte];
            const auto value = target(byte);
            if (value == target(representative_[cls])) continue;
            const auto entry = splits.try_emplace({cls, value}, static_cast<unsigned char>(width_));
            if (entry.second) representative_[width_++] = static_cast<unsigned char>(byte);
            index_[byte] = entry.first->second;
        }
    }

    DFAByteClasses finish() const {
        DFAByteClasses result;
        std::array<unsigned char, byte_count> numbered{};
        result.representatives.reserve(width_);
        for (std::size_t byte = 0; byte < byte_count; ++byte) {
            const auto cls = index_[byte];
            if (representative_[cls] == byte) {
                numbered[cls] = static_cast<unsigned char>(result.representatives.size());
                result.representatives.push_back(static_cast<unsigned char>(byte));
            }
            result.index[byte] = numbered[cls];
        }
        return result;
    }
};

inline DFAByteClasses nfa_byte_classes(const NFA& nfa) {
    ByteClassPartition partition;
    for (const auto& state : nfa.states()) {
        for (const auto& edge : state.edges) {
            if (edge.bytes.all()) continue;
            partition.refine([&](std::size_t byte) { return edge.bytes[byte]; });
            if (partition.complete()) return partition.finish();
        }
    }
    return partition.finish();
}

} // namespace detail

// Partial DFA: no_state denotes a missing transition. The default DFA rejects all input.
class DFA {
    std::vector<DFAState> states_{1};
    StateId start_ = 0;

public:
    DFA() = default;

    explicit DFA(std::vector<DFAState> states, StateId start = 0)
        : states_(std::move(states)), start_(start) {
        if (start_ >= states_.size()) throw std::invalid_argument("DFA: invalid start state");
        for (const auto& state : states_)
            for (auto target : state.transitions)
                if (target != no_state && target >= states_.size())
                    throw std::invalid_argument("DFA: invalid transition");
    }

    StateId start() const { return start_; }
    const std::vector<DFAState>& states() const { return states_; }

    DFAByteClasses byte_classes() const {
        detail::ByteClassPartition partition;
        for (const auto& state : states_) {
            partition.refine([&](std::size_t byte) { return state.transitions[byte]; });
            if (partition.complete()) break;
        }
        return partition.finish();
    }

    std::optional<DFAMatch> match_prefix(std::string_view input) const {
        std::optional<DFAMatch> best;
        auto state = start_;
        if (states_.at(state).acceptance) best = DFAMatch{0, *states_[state].acceptance};
        const auto* bytes = reinterpret_cast<const unsigned char*>(input.data());
        for (std::size_t i = 0; i < input.size(); ++i) {
            state = states_[state].transitions[bytes[i]];
            if (state == no_state) break;
            if (states_[state].acceptance) best = DFAMatch{i + 1, *states_[state].acceptance};
        }
        return best;
    }
};

// Subset construction with a budget for distinct reachable subsets, including
// the start. Throws length_error rather than returning a partial DFA.
inline DFA determinize_bounded(const NFA& nfa, std::size_t max_states) {
    const auto& source = nfa.states();
    if (nfa.start() >= source.size()) throw std::invalid_argument("NFA: no start state");
    if (max_states == 0) throw std::length_error("DFA: determinization state budget exceeded");
    detail::EpsilonClosure closure(nfa);
    const auto alphabet = detail::nfa_byte_classes(nfa);
    const auto width = alphabet.representatives.size();

    std::map<std::vector<StateId>, StateId> indices;
    std::vector<const std::vector<StateId>*> subsets; // Map keys remain stable on insertion.
    std::vector<DFAState> states;
    auto intern = [&](std::vector<StateId> subset) {
        std::sort(subset.begin(), subset.end());
        auto found = indices.lower_bound(subset);
        if (found != indices.end() && found->first == subset) return found->second;
        if (states.size() >= max_states) throw std::length_error("DFA: determinization state budget exceeded");
        auto entry = indices.emplace_hint(found, std::move(subset), states.size());
        subsets.push_back(&entry->first);
        states.emplace_back();
        return entry->second;
    };
    intern(closure.visit(nfa.start()));
    std::vector<std::vector<StateId>> seeds(width);
    for (StateId id = 0; id < subsets.size(); ++id) {
        for (const auto& accept_state : *subsets[id]) {
            const auto& state = source[accept_state];
            if (state.acceptance && (!states[id].acceptance || *state.acceptance < *states[id].acceptance))
                states[id].acceptance = state.acceptance;
            for (const auto& edge : state.edges)
                for (std::size_t cls = 0; cls < width; ++cls)
                    if (edge.bytes[alphabet.representatives[cls]]) seeds[cls].push_back(edge.target);
        }
        std::array<StateId, byte_count> targets;
        for (std::size_t cls = 0; cls < width; ++cls) {
            const auto& starts = seeds[cls];
            targets[cls] = starts.empty() ? no_state : intern(closure.visit(starts.begin(), starts.end()));
            seeds[cls].clear();
        }
        for (std::size_t byte = 0; byte < byte_count; ++byte)
            states[id].transitions[byte] = targets[alphabet.index[byte]];
    }
    return DFA(std::move(states));
}

// The number of reachable subsets can be exponential. Use
// determinize_bounded when the input NFA is subject to a state budget.
inline DFA determinize(const NFA& nfa) {
    return determinize_bounded(nfa, no_state);
}

} // namespace firestone::lr
