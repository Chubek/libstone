#include <smtlib2/smtlib2.hpp>
#include "odr_solvers.hpp"

std::vector<std::string> run_in_other_tu(std::string_view script) {
    smtlib2::Session session(64);
    std::vector<std::string> replies;
    for (const auto& reply : session.execute(script))
        replies.push_back(reply.text);
    return replies;
}

smtlib2::sygus::Result synthesize_in_other_tu(std::string_view script) {
    return smtlib2::sygus::solve(script);
}
