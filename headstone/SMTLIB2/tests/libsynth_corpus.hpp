// Included by session_bitvector.cpp after its proof reader. No Firestone
// dependency: the generator is offline and only its bytes are used here.
#ifndef SMTLIB2_TESTS_LIBSYNTH_CORPUS_HPP
#define SMTLIB2_TESTS_LIBSYNTH_CORPUS_HPP

#include <algorithm>
#include <initializer_list>
#include <map>
#include <string_view>

#ifdef LIBSYNTH_CORPUS_MEASURE
#include <iostream>
#endif

namespace {
namespace libsynth_corpus {

struct Query { std::string_view script, names; };
#include "libsynth_queries.inc"

struct Source {
    bv_solver::Environment inputs;
    std::map<std::string, SExpr> definitions;
    std::vector<SExpr> assertions;
};

// The fixture subset uses only nullary definitions in dependency order and
// no binders. Expand the original assertions for direct tree evaluation,
// without asking Session to validate its own reply or re-solving the query.
SExpr expand(SExpr term, const std::map<std::string, SExpr>& definitions) {
    if (!term.is_list) {
        const auto found = definitions.find(term.atom);
        if (found != definitions.end()) return found->second;
    } else {
        for (auto& child : term.children) child = expand(std::move(child), definitions);
    }
    return term;
}

std::vector<std::string> requested_names(const Query& query) {
    std::vector<std::string> names;
    for (const auto& name : parse(query.names)) names.push_back(name.atom);
    return names;
}

Source read_source(const Query& query) {
    Source source;
    std::vector<std::string> declared;
    for (const auto& command : parse(query.script)) {
        const auto& parts = command.children;
        const auto& kind = parts.at(0).atom;
        if (kind == "declare-fun") {
            assert(parts.at(2).is_list && parts.at(2).children.empty());
            const auto& sort = parts.at(3);
            assert(sort.atom == "Bool" || print(sort) == "(_ BitVec 64)");
            assert(source.inputs.emplace(parts[1].atom, sort.is_list ? 64 : 0).second);
            declared.push_back(parts[1].atom);
        } else if (kind == "define-fun") {
            assert(parts.at(2).is_list && parts.at(2).children.empty());
            assert(source.definitions.emplace(parts[1].atom,
                       expand(parts.at(4), source.definitions)).second);
        } else if (kind == "assert") {
            source.assertions.push_back(expand(parts.at(1), source.definitions));
        } else {
            assert(kind == "set-logic" || kind == "set-option" || kind == "check-sat");
        }
    }
    assert(!source.assertions.empty());
    if (!query.names.empty()) assert(requested_names(query) == declared);
    return source;
}

bool satisfies(const Source& source, const bv_solver::WideModel& model) {
    for (const auto& term : source.assertions) {
        assert(bv_solver::width_arbitrary(term, source.inputs) == 0);
        if (bv_solver::value_arbitrary(term, source.inputs, model) != Integer(1)) return false;
    }
    return true;
}

struct Case {
    const Query& query;
    CheckResult answer;
    // In the producer's requested order (unsigned BV bits). Empty for
    // non-unique models: require the declared sorts and source replay instead.
    std::vector<Integer> model;
    unsigned intermediate_width = 0;
    unsigned intermediate_bit = 0; // For these cases the wide result is a power of two.
};

constexpr std::size_t corpus_bits = 256;
constexpr std::size_t corpus_work = 10'000'000;

// Return the observable transcript for a determinism check in another Session.
SatLimits work_limit(std::size_t work) {
    SatLimits limits;
    limits.max_work = work;
    return limits;
}

std::string run(const Case& test, std::size_t max_bits = corpus_bits,
                SatLimits limits = work_limit(corpus_work),
                std::initializer_list<std::string_view> allowed_unknown = {}) {
    const auto source = read_source(test.query);
    Session session(max_bits, limits, LogicMode::require_explicit, SyntaxMode::smtlib26,
                    FileOutputPolicy::streams_only);
    if (test.answer == CheckResult::unsat) session.execute("(set-option :produce-proofs true)");
    const auto replies = session.execute(test.query.script);
    assert(replies.size() == 1 && replies.front().kind == ResponseKind::check_result);
    auto transcript = replies.front().text;
    const auto status = std::get<CheckResult>(replies.front().payload);
    if (status == CheckResult::unknown) {
        const auto& narrow = session.last_bv_result();
        const auto& wide = session.last_wide_bv_result();
        assert(narrow || wide);
        const auto& reason = wide ? wide->reason : narrow->reason;
        assert(std::find(allowed_unknown.begin(), allowed_unknown.end(), reason) != allowed_unknown.end());
        assert(wide ? wide->model.empty() : narrow->model.empty());
        const auto reply = session.execute("(get-info :reason-unknown)").at(0);
        const auto& info = std::get<InfoResponse>(reply.payload);
        assert(info.keyword == ":reason-unknown" && info.value == '"' + reason + '"');
        assert(reply.text == "(:reason-unknown " + info.value + ")");
        return transcript + '\n' + reply.text; // Never send get-value after unknown.
    }
    assert(status == test.answer);
    if (status == CheckResult::unsat) {
        const auto proof = session.execute("(get-proof)").at(0);
        assert(std::get<ProofResponse>(proof.payload).independently_checked);
        const auto cnf = parse_bv_proof(proof.text);
        assert(check_unsat_certificate(cnf.variables, cnf.clauses, cnf.certificate));
        // Separately refute the actual source: the only free input is one Bool,
        // so these two tree evaluations cover its entire domain, not a projection.
        assert(source.inputs.size() == 1 && source.inputs.at("x0") == 0);
        for (int bit : {0, 1}) assert(!satisfies(source, {{"x0", Integer(bit)}}));
        return transcript + '\n' + proof.text;
    }

    const auto names = requested_names(test.query);
    const auto values = session.execute("(get-value (" + std::string(test.query.names) + "))").at(0);
    const auto& bindings = std::get<BVValuesResponse>(values.payload).bindings;
    assert(bindings.size() == names.size());
    assert(test.model.empty() || bindings.size() == test.model.size());
    bv_solver::WideModel model;
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const auto& [term, binding] = bindings[i];
        assert(!term.is_list && term.atom == names[i]);
        assert(binding.width == source.inputs.at(names[i]));
        const Integer bits(std::to_string(binding.value));
        if (!test.model.empty()) assert(bits == test.model[i]);
        assert(model.emplace(names[i], bits).second);
    }
    assert(model.size() == source.inputs.size() && satisfies(source, model));
    transcript += '\n' + values.text;

    if (test.intermediate_width != 0) {
        // Find ((_ extract 63 0) WIDE-OP). Request that exact subterm, not a
        // separately written stand-in. WIDE-OP also occurs in the fit test.
        const auto truncation = std::find_if(source.definitions.begin(), source.definitions.end(),
            [](const auto& entry) {
                const auto& term = entry.second;
                return term.is_list && print(term.children.at(0)) == "(_ extract 63 0)";
            });
        assert(truncation != source.definitions.end());
        const auto& intermediate = truncation->second.children.at(1);
        const auto reply = session.execute("(get-value (x0 " + print(intermediate) + "))").at(0);
        const auto& pairs = std::get<WideBVValuesResponse>(reply.payload).bindings;
        assert(pairs.size() == 2 && pairs[0].first.atom == "x0");
        assert(pairs[0].second.width == source.inputs.at("x0"));
        assert(pairs[0].second.value == model.at("x0"));
        assert(print(pairs[1].first) == print(intermediate));
        assert(pairs[1].second.width == test.intermediate_width);
        assert(pairs[1].second.value == (Integer(1) << test.intermediate_bit));
        assert(pairs[1].second.value == bv_solver::value_arbitrary(intermediate, source.inputs, model));
        transcript += '\n' + reply.text;
    }
    return transcript;
}

#ifdef LIBSYNTH_CORPUS_MEASURE
// Development-only phase probe for the legacy backend. In this implementation
// BitBlast::fresh consumes exactly one unit per attempted new input/gate ID;
// attempts after the ceiling still spend until the instruction returns.
void measure(const char* label, const Case& test) {
    const auto source = read_source(test.query);
    sat_detail::WorkBudget work{corpus_work - source.inputs.size()};
    bv_solver::detail::Program tape;
    assert(source.assertions.size() == 1);
    assert(bv_solver::detail::compile(source.assertions.front(), source.inputs, tape,
                                      0, &work, nullptr, 4096) == 0);
    const auto before = work.remaining;
    bv_solver::detail::BitBlast blast(work);
    const bool built = bv_solver::detail::blast(tape, blast);
    std::cout << label << ": tape=" << tape.size() << ", ID attempts=" << before - work.remaining
              << ", construction=" << (built ? "success" : "failed") << '\n';
    for (std::size_t budget : {10'000'000u, 100'000'000u, 1'000'000'000u})
        std::cout << "  work=" << budget << ": "
                  << run(test, corpus_bits, work_limit(budget), {"BV work limit"}) << '\n';
}
#endif

// Transitional comparison: on the legacy backend, the generic work reply
// masks two measured limits. On a backend with an explicit gate budget,
// require both normal-budget answers and exercise a separate construction cap.
template <class Limits>
void arithmetic_budget(Limits limits, const Case& increment, const Case& product, long) {
    for (const auto* test : {&increment, &product}) {
        const auto first = run(*test, corpus_bits, limits, {"BV work limit"});
        assert(first == run(*test, corpus_bits, limits, {"BV work limit"}));
    }
}

template <class Limits>
auto arithmetic_budget(Limits limits, const Case& increment, const Case& product, int)
    -> decltype((void)limits.max_bv_gates) {
    for (const auto* test : {&increment, &product}) {
        const auto first = run(*test, corpus_bits, limits);
        assert(first == run(*test, corpus_bits, limits));
    }
    limits.max_bv_gates = 1;
    assert(run(product, corpus_bits, limits, {"BV gate limit"}).find("unknown\n") == 0);
}

void exercise() {
    const Integer negative_one("18446744073709551615");
    const Integer max_signed("9223372036854775807");
    const Case symbolic_add{add, CheckResult::sat, {max_signed}, 65, 63};
    const Case symbolic_square{square, CheckResult::sat, {}}; // Any overflowing BV64 input.
    const Case mixed{signed_lt, CheckResult::sat, {negative_one, Integer(1), Integer(1)}};
    const Case cases[] = {
        {add_at_max, CheckResult::sat, {max_signed}, 65, 63},
        {guarded_ite, CheckResult::sat, {Integer(0)}, 65, 63},
        {guarded_ite_safe, CheckResult::unsat, {}},
        {guarded_ite_defined, CheckResult::unsat, {}},
        {guarded_ground_square, CheckResult::sat, {Integer(0)}, 128, 126},
        {short_and, CheckResult::sat, {Integer(1)}},
        {short_or, CheckResult::sat, {Integer(0)}},
        mixed,
        {signed_le, CheckResult::sat, {negative_one, Integer(1), Integer(1)}},
        {signed_le_equal, CheckResult::sat, {negative_one}},
    };
    for (const auto& test : cases) {
        const auto first = run(test);
        assert(first == run(test));
    }
    // Same exact script: 64+1+64 referenced bits. Lowering just that cap
    // changes SAT into explicitly budgeted unknown, not UNSAT or a bad model.
    assert(run(mixed, 128, work_limit(corpus_work), {"BV search bit limit"}).find("unknown\n") == 0);
    assert(run(mixed, 129).find("sat\n") == 0);
    assert(run(cases[0], corpus_bits, work_limit(1), {"BV work limit"}).find("unknown\n") == 0);
    arithmetic_budget(work_limit(corpus_work), symbolic_add, symbolic_square, 0);
#ifdef LIBSYNTH_CORPUS_MEASURE
    measure("x+1", symbolic_add);
    measure("x*x", symbolic_square);
#endif
}

} // namespace libsynth_corpus
} // namespace
#endif
