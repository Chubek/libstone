#include <smtlib2/smtlib2.hpp>
#include <smtlib2/sygus.hpp>

#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void rejects(smtlib2::Session& session, std::string_view command,
             smtlib2::ErrorCategory expected) {
    try {
        session.execute(command);
    } catch (const smtlib2::Error& error) {
        require(error.category() == expected, "wrong SyGuS rejection category");
        return;
    }
    throw std::runtime_error("unexpectedly accepted SyGuS input");
}
} // namespace

int main() {
    try {
        using smtlib2::ErrorCategory;
        smtlib2::Session session;
        // The SMT-LIB Session does not dispatch SyGuS commands.
        for (auto logic : {"(set-logic BV)", "(set-logic LIA)", "(set-logic NIA)"})
            rejects(session, logic, ErrorCategory::unsupported);
        rejects(session, "(synth-fun f ((x (_ BitVec 8))) (_ BitVec 8))",
                ErrorCategory::syntax);
        rejects(session, "(check-synth)", ErrorCategory::syntax);

        const auto synthesis = smtlib2::sygus::solve(
            "(set-logic NIA)(synth-fun f ((a Int)) Int ((N Int)) ((N Int (a (* a a)))))"
            "(constraint (= (f (- 3)) 9))(constraint (= (f 4) 16))(check-synth)");
        require(synthesis.status == smtlib2::sygus::Status::solution &&
                    smtlib2::sygus::render(synthesis) == "((define-fun f ((a Int)) Int (* a a)))",
                "wrong installed SyGuS solution");

        const auto replies = session.execute(
            "(set-option :produce-models true)(set-logic QF_BV)"
            "(declare-const x (_ BitVec 8))(assert (= (bvadd x #x01) #x00))"
            "(check-sat)(get-value (x))(push 1)(assert (distinct x #xff))"
            "(check-sat)(pop 1)(check-sat)");
        require(replies.size() == 4 && replies[0].text == "sat" &&
                    replies[2].text == "unsat" && replies[3].text == "sat",
                "wrong installed QF_BV result sequence");
        const auto& values = std::get<smtlib2::BVValuesResponse>(replies[1].payload);
        require(values.bindings.size() == 1 && values.bindings[0].first.atom == "x" &&
                    values.bindings[0].second.width == 8 &&
                    values.bindings[0].second.value == 255,
                "wrong installed QF_BV witness");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
