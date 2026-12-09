#include "odr_solvers.hpp"
#include <smtlib2/smtlib2.hpp>

#include <iostream>
#include <utility>

int main() {
    constexpr std::string_view script =
        "(set-option :produce-models true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 17))(assert (= x (_ bv42 17)))"
        "(check-sat)(get-value (x))";
    smtlib2::Session local(64);
    // Keep both sessions live; identical names and scripts must not share state.
    std::vector<std::string> replies;
    for (const auto& reply : local.execute(script))
        replies.push_back(reply.text);
    if (replies != run_in_other_tu(script)) {
        std::cerr << "solver output differed across translation units\n";
        return 1;
    }
    if (replies.size() != 2 || replies.front() != "sat") {
        std::cerr << "expected SAT and a model; replies:";
        for (const auto& reply : replies) std::cerr << ' ' << reply;
        std::cerr << '\n';
        return 1;
    }
    if (local.execute("(get-value (x))").at(0).text != replies.back()) {
        std::cerr << "the other session changed the local model\n";
        return 1;
    }

    constexpr std::string_view proof_script =
        "(set-option :produce-proofs true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 17))(assert (= x (_ bv42 17)))"
        "(assert (= x (_ bv43 17)))(check-sat)(get-proof)";
    constexpr std::string_view unknown_script =
        "(set-logic QF_BV)(declare-const x (_ BitVec 65))"
        "(assert (= x (_ bv42 65)))(check-sat)(get-info :reason-unknown)";
    for (const auto& test : {std::pair{proof_script, "unsat"},
                             std::pair{unknown_script, "unknown"}}) {
        smtlib2::Session session(64);
        replies.clear();
        for (const auto& reply : session.execute(test.first))
            replies.push_back(reply.text);
        if (replies.size() != 2 || replies.front() != test.second
            || replies != run_in_other_tu(test.first)) {
            std::cerr << "proof or unknown reason differed across translation units\n";
            return 1;
        }
    }
    constexpr std::string_view synthesis =
        "(set-logic LIA)(synth-fun f () Int ((N Int)) ((N Int (0 1))))"
        "(constraint (= f 1))(check-synth)";
    const auto here = smtlib2::sygus::solve(synthesis);
    const auto there = synthesize_in_other_tu(synthesis);
    if (here.status != smtlib2::sygus::Status::solution || here.status != there.status ||
        here.work != there.work || here.candidates != there.candidates ||
        smtlib2::sygus::render(here) != smtlib2::sygus::render(there)) {
        std::cerr << "SyGuS result differed across translation units\n";
        return 1;
    }
}
