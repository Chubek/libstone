#pragma once
#include "sexpr.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace smtlib2::sygus {
enum class Status { solution, infeasible, unknown, unsupported };

struct SearchLimits {
    std::size_t max_depth = 6;       // grammar derivation height (a terminal has height 1)
    std::size_t max_terms = 4096;    // stored distinct terms across all nonterminals
    std::size_t max_work = 200000;   // enumeration and replay units
    std::size_t max_term_nodes = 512;
    std::size_t max_universal_bits = 8; // exhaustive valuation, never sampling
    smtlib2::Limits reader{};
};

struct Result {
    Status status = Status::unknown;
    std::optional<SExpr> definition; // present only for a replayed solution
    std::string reason;
    std::size_t work = 0;
    std::size_t candidates = 0;
};

namespace detail {
struct Nonterminal {
    SExpr name;
    SExpr sort;
    std::vector<SExpr> productions;
};

struct Spec {
    std::string logic;
    std::vector<SExpr> helpers;     // complete define-fun commands in order
    std::vector<SExpr> variables;   // (symbol sort) for universally declared variables
    SExpr target;
    SExpr parameters;             // list of (symbol sort) pairs
    SExpr result_sort;
    std::vector<Nonterminal> grammar; // start at index 0
    std::vector<SExpr> constraints;
};

struct Budget {
    std::size_t left;
    bool spend(std::size_t amount = 1) {
        if (amount > left) { left = 0; return false; }
        left -= amount;
        return true;
    }
};
} // namespace detail
} // namespace smtlib2::sygus
