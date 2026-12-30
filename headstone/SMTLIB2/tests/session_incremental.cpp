#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/session.hpp>
#include <cassert>

using namespace smtlib2;

static void scalar_disjunction_witnesses() {
    Session s;
    s.execute("(set-option :produce-models true)(set-logic QF_LIA)"
              "(declare-const x Int)(assert (<= 0 x 3))"
              "(assert (or (= x 1) (= x 2)))"
              "(assert (or (= x 2) (= x 3)))");
    assert(s.execute("(check-sat)(get-value (x))").back().text == "((x 2))");
    s.execute("(push 1)(assert (= x 0))");
    // Each branch is unsatisfiable, but the fallback has no combined proof.
    assert(s.execute("(check-sat)").back().text == "unknown");
    s.execute("(pop 1)");
    assert(s.execute("(check-sat)").back().text == "sat");
    Session nested;
    nested.execute("(set-logic QF_LIA)(declare-const x Int)"
                   "(assert (not (and (= x 1) (= x 2))))");
    assert(nested.execute("(check-sat)").back().text == "unknown");
    Session mixed;
    mixed.execute("(set-option :produce-models true)(set-logic ALL)"
                  "(declare-const x Int)(declare-const b Bool)"
                  "(assert (or (and b (= x 1)) (and (not b) (= x 2))))"
                  "(assert b)(assert (= x 1))");
    assert(mixed.execute("(check-sat)").back().text == "sat");
    assert(mixed.execute("(get-value (x b))").back().text == "((x 1) (b true))");
    mixed.execute("(push 1)(assert (not b))");
    assert(mixed.execute("(check-sat)").back().text != "sat");
    mixed.execute("(pop 1)");
    try { mixed.execute("(assert (or (= x 1) (= x b)))"); assert(false); }
    catch (const Error& e) { assert(e.category() == ErrorCategory::semantic); }
    assert(mixed.execute("(check-sat)").back().text == "sat");
    Session too_many;
    std::string script = "(set-logic QF_LIA)(declare-const x Int)(assert (or";
    for (int i = 0; i < 65; ++i) script += " (= x " + std::to_string(i) + ")";
    script += "))(check-sat)";
    assert(too_many.execute(script).back().text == "unknown");
    assert(too_many.last_unknown_diagnostic()->category == UnknownCategory::resource_limit);
}

int main() {
    scalar_disjunction_witnesses();
    Session s;
    // Model queries require the now-default-false production option.
    s.execute("(set-option :produce-models true)");
    s.execute("(declare-const a Bool)(declare-const b Bool)(assert (or a b))(check-sat)");
    assert(s.encoded_assertion_count() == 1);
    s.execute("(push 2)(assert (not a))");
    assert(s.encoded_assertion_count() == 1);
    assert(s.execute("(check-sat-assuming ((not b)))").back().text == "unsat");
    assert(s.execute("(check-sat)(get-value (a b))").back().text == "((a false) (b true))");
    assert(s.encoded_assertion_count() == 2);
    for (auto bad : {"(pop 3)", "(push 1023)", "(assert missing)", "(declare-const a Bool)",
                     "(check-sat-assuming (missing))"}) {
        try { s.execute(bad); assert(false); } catch (const Error&) {}
        assert(s.execute("(get-value (b))").back().text == "((b true))");
        assert(s.encoded_assertion_count() == 2);
    }
    Session copy = s;
    // Fill the remaining scope capacity without replacing the live encoding.
    s.execute("(push 1022)");
    assert(s.last_result().model.empty() && s.encoded_assertion_count() == 2);
    assert(s.execute("(check-sat)").back().text == "sat");
    try {
        s.execute("(push 1)");
        assert(false);
    } catch (const Error& error) {
        assert(error.category() == ErrorCategory::resource_limit);
    }
    assert(s.last_result().model.at("b") && s.encoded_assertion_count() == 2);
    s.execute("(pop 1022)");
    assert(s.last_result().model.empty() && s.encoded_assertion_count() == 2);
    s.execute("(pop 2)");
    assert(s.encoded_assertion_count() == 1);
    assert(s.execute("(check-sat-assuming ((not b)))").back().text == "sat");
    assert(copy.execute("(check-sat-assuming ((not b)))").back().text == "unsat");
    s.execute("(push 1)(declare-const c Bool)(assert c)(check-sat)");
    assert(s.last_result().model.at("c"));
    s.execute("(pop 1)(check-sat)");
    assert(!s.last_result().model.count("c"));
    // First-level declarations survive reset-assertions, so the new model
    // still assigns a and b even though their assertions were removed.
    s.execute("(reset-assertions)(check-sat)");
    assert(!s.last_result().model.empty() && s.last_result().model.count("a")
           && s.last_result().model.count("b"));
    SatLimits cap;
    cap.max_cnf_variables = 2;
    Session limited(1, cap);
    limited.execute("(declare-const a Bool)(assert (and a a))(push 1)(assert (or a a))");
    assert(limited.execute("(check-sat)").back().text == "unknown");
    limited.execute("(pop 1)");
    assert(limited.encoded_assertion_count() == 1);
    assert(limited.execute("(check-sat)").back().text == "sat");
}
