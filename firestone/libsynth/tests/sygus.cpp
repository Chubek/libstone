#include "SyGuS.hpp"
#include <smtlib2/sygus.hpp>

#include <optional>
#include <string>
#include <string_view>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::sygus_wire;

int main() {
    Request request{"2.1", "LIA", "grammars",
                    "(declare-var x Int)", "(synth-fun target ((x Int)) Int)",
                    "(constraint (= (target x) x))", "", ""};
    const auto script = render(request);
    if (script.find("(set-logic LIA)") == std::string::npos ||
        script.find("(check-synth)") == std::string::npos) return 1;

    const Provenance provenance{};
    const auto solution = classify("((define-fun target () Int 1))\n", "", provenance);
    if (solution.status != SynthesisReply::Solution ||
        solution.definitions.size() != 1) return 2;
    if (classify("infeasible", "", provenance).status !=
        SynthesisReply::ClaimedInfeasible) return 3;
    if (classify("fail", "", provenance).status != SynthesisReply::Fail) return 4;
    if (classify("", "", provenance).status != SynthesisReply::TransportFailure)
        return 5;

    auto decode = [](const std::string&) -> std::optional<int> { return 7; };
    auto validate = [](int) noexcept { return Verification::Accepted; };
    const auto accepted = accept<int>("((define-fun target () Int 1))", decode,
        validate, Budget::bounded(20, 20, 2, 20, 0), provenance);
    if (accepted.status != SearchStatus::Found || !accepted.candidate ||
        *accepted.candidate != 7) return 6;

    const auto infeasible = accept<int>("infeasible", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    const auto failed = accept<int>("fail", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    if (infeasible.status != SearchStatus::Unknown ||
        failed.status != SearchStatus::Unknown) return 7;

    const Request examples{"2.1", "BV", "packed-results", "",
        "(synth-fun target ((a (_ BitVec 2))) (_ BitVec 2)"
        " ((N (_ BitVec 2))) ((N (_ BitVec 2) (a #b01))))",
        "(constraint (= (target #b00) #b01))"
        "(constraint (= (target #b11) #b01))", "", ""};
    const auto result = smtlib2::sygus::solve(render(examples));
    if (result.status != smtlib2::sygus::Status::solution || result.candidates != 2)
        return 8;
    const auto decode_body = [](const std::string& text) -> std::optional<std::string> {
        const auto forms = smtlib2::parse(text);
        if (forms.size() != 1 || forms[0].children.size() != 5 ||
            forms[0].children[0].atom != "define-fun" ||
            forms[0].children[1].atom != "target") return std::nullopt;
        return smtlib2::print(forms[0].children[4]);
    };
    const auto verify_body = [](const std::string& body) {
        return body == "#b01" ? Verification::Accepted : Verification::Refuted;
    };
    const auto witnessed = accept<std::string>(smtlib2::sygus::render(result), decode_body,
        verify_body, Budget::bounded(20, 20, 2, 20, 0), provenance);
    if (witnessed.status != SearchStatus::Found || witnessed.candidate != "#b01") return 9;
    smtlib2::sygus::SearchLimits limits;
    limits.max_terms = 1;
    const auto limited = smtlib2::sygus::solve(render(examples), limits);
    const auto declined = accept<std::string>(smtlib2::sygus::render(limited), decode_body,
        verify_body, Budget::bounded(20, 20, 2, 20, 0), provenance);
    return limited.status == smtlib2::sygus::Status::unknown &&
           declined.status == SearchStatus::Unknown && !declined.candidate ? 0 : 10;
}
