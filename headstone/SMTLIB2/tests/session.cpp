#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/session.hpp>
#include <cassert>
#include <string>

using namespace smtlib2;

namespace {
Error rejects(Session& session, std::string_view script) {
    try {
        session.execute(script);
    } catch (const Error& error) {
        return error;
    }
    throw std::runtime_error("expected command to fail: " + std::string(script));
}

void finite_lia() {
    Session s;
    s.execute("(set-option :produce-models true)(set-option :produce-proofs true)"
              "(set-logic QF_LIA)(declare-const x Int)(declare-const y Int)"
              "(assert (and (<= (- 2) x 2) (>= y (- 1)) (< y 2) (= (+ x y) 1)))");
    assert(s.execute("(check-sat)").back().text == "sat");
    const auto model = s.execute("(get-model)").back();
    const auto bindings = std::get<IntModelResponse>(model.payload).bindings;
    assert(bindings.at("x") + bindings.at("y") == 1);
    assert(s.execute("(get-value ((+ x y)))").back().text == "(((+ x y) 1))");
    assert(rejects(s, "(assert (= z 1))").category() == ErrorCategory::semantic);
    assert(s.execute("(check-sat)").back().text == "sat");
    s.execute("(push 1)(assert (not (= (+ x y) 1)))");
    assert(s.execute("(check-sat)").back().text == "unsat");
    const auto proof = s.execute("(get-proof)").back();
    assert(std::get<ProofResponse>(proof.payload).independently_checked);
    assert(proof.text.find("(lia-enumeration (bounds") != std::string::npos);
    const auto parsed_proof = parse(proof.text);
    const auto& refutation = parsed_proof.at(0).children.at(1).children;
    auto read_integer = [](const SExpr& e) -> Integer {
        return e.is_list ? -parse_numeral(e.children.at(1).atom) : parse_numeral(e.atom);
    };
    LiaProblem reconstructed;
    for (std::size_t i = 1; i < refutation[1].children.size(); ++i) {
        const auto& bound = refutation[1].children[i].children;
        reconstructed.bounds.push_back({read_integer(bound.at(0)), read_integer(bound.at(1))});
    }
    for (std::size_t i = 1; i < refutation[2].children.size(); ++i) {
        const auto& fields = refutation[2].children[i].children;
        LiaConstraint c;
        const auto& relation = fields[0].atom;
        if (relation == "le") c.relation = LiaRelation::le;
        else if (relation == "ge") c.relation = LiaRelation::ge;
        else if (relation == "ne") c.relation = LiaRelation::ne;
        else {
            assert(relation == "eq");
            c.relation = LiaRelation::eq;
        }
        for (const auto& coefficient : fields[1].children) c.coefficients.push_back(read_integer(coefficient));
        c.constant = read_integer(fields[2]);
        reconstructed.constraints.push_back(std::move(c));
    }
    LiaCertificate certificate;
    for (std::size_t i = 1; i < refutation[3].children.size(); ++i)
        certificate.violated.push_back(std::stoul(refutation[3].children[i].atom));
    assert(check_lia_certificate(reconstructed, certificate));
    certificate.violated.pop_back();
    assert(!check_lia_certificate(reconstructed, certificate));
    s.execute("(pop 1)");
    assert(s.execute("(check-sat)").back().text == "sat");
    Session unbounded;
    unbounded.execute("(set-option :produce-models true)(set-logic QF_LIA)"
                      "(declare-const x Int)(declare-const unused Int)(assert (> x 0))");
    assert(unbounded.execute("(check-sat)").back().text == "sat");
    assert(unbounded.execute("(get-value (x unused))").back().text == "((x 1) (unused 0))");
    unbounded.execute("(push 1)(assert (distinct x 1))");
    // The chosen point is ruled out, but x = 2 still satisfies the formula.
    assert(unbounded.execute("(check-sat)").back().text == "unknown");
    unbounded.execute("(pop 1)(assert (or (= x 0) (= x 1)))");
    assert(unbounded.execute("(check-sat)").back().text == "sat");
    assert(unbounded.execute("(get-value (x))").back().text == "((x 1))");
    assert(rejects(unbounded, "(assert (= (* x x) 2))").category() == ErrorCategory::unsupported);
    Session exhaustion(10, SatLimits{262144, 2097152, 1, 512});
    exhaustion.execute("(set-logic QF_LIA)(declare-const x Int)(assert (and (<= 0 x) (<= x 3)))");
    assert(exhaustion.execute("(check-sat)").back().text == "unknown");
    Session different;
    different.execute("(set-logic QF_LIA)(declare-const x Int)"
                      "(assert (and (= x 1) (distinct x 1)))");
    assert(different.execute("(check-sat)").back().text == "unsat");
    Session distinct_sat;
    distinct_sat.execute("(set-option :produce-models true)(set-logic QF_LIA)"
                         "(declare-const x Int)"
                         "(assert (not (or (< (* (- 3) x) (- 7)) (> (* (- 3) x) 2))))"
                         "(assert (distinct 0 2 x))");
    assert(distinct_sat.execute("(check-sat)").back().text == "sat");
    assert(distinct_sat.execute("(get-value (x))").back().text == "((x 1))");
    distinct_sat.execute("(push 1)(assert (= (* 2 x) 1))");
    assert(distinct_sat.execute("(check-sat)").back().text == "unsat");
    distinct_sat.execute("(pop 1)(assert (distinct 0 x 0))");
    assert(distinct_sat.execute("(check-sat)").back().text == "unsat");
    Session assuming;
    assuming.execute("(set-option :produce-unsat-assumptions true)(set-logic QF_LIA)"
                     "(declare-const x Int)(assert (and (<= 0 x) (<= x 2)))");
    assert(assuming.execute("(check-sat-assuming ((> x 3)))").back().text == "unsat");
    assert(assuming.execute("(get-unsat-assumptions)").back().text == "((> x 3))");
    Session scopes;
    scopes.execute("(set-logic QF_LIA)(push 1)(declare-const x Int)(pop 1)");
    assert(rejects(scopes, "(assert (= x 0))").category() == ErrorCategory::semantic);
    // A first-level declaration survives reset-assertions; the declaration in
    // a popped level above did not.
    scopes.execute("(declare-const x Int)(reset-assertions)(assert (= x 0))"
                   "(check-sat)");
    assert(scopes.last_result().status == CheckResult::sat);
    Session opposite;
    opposite.execute("(set-logic QF_LIA)(declare-const x Int)(assert (and (> x 1) (< x 1)))");
    assert(opposite.execute("(check-sat)").back().text == "unsat");
}

void strict_lia_product_grammar() {
    Session s(SyntaxMode::smtlib26);
    s.execute("(set-option :produce-models true)(set-logic QF_LIA)(declare-const x Int)"
              "(define-fun y () Int x)(assert (= x 7))(check-sat)");
    for (const char* product : {"(* 2 (+ x x))", "(* 1 2)", "(* x x)", "(* x (- (- 1)))",
                                "(* 1 x x)", "(* (let ((c 2)) c) x)", "(* 1 y)", "(* 1 (! x :a))",
                                "(let ((x x)) (* 1 x))", "(let ((c 2)) (* c x))"}) {
        std::string source = "(get-value (" + std::string(product) + "))";
        assert(rejects(s, source).category() == ErrorCategory::semantic);
        const auto ast = parse_script(source, {}, SyntaxMode::smtlib26);
        try {
            ints::validate_qf_lia_products(ast.commands.front(), [](const auto& name) { return name == "x"; });
            assert(false);
        } catch (const Error& e) { assert(e.category() == ErrorCategory::semantic); }
    }
    assert(rejects(s, "(define-fun f ((x Int)) Int (* 1 x))").category() == ErrorCategory::semantic);
    assert(s.execute("(get-value (((as * Int) (as x Int) (- 2)) (let ((x 0) (v (* |x| 2))) v)))")
               .back().text == "((((as * Int) (as x Int) (- 2)) (- 14)) ((let ((x 0) (v (* |x| 2))) v) 14))");
    for (auto mode : {SyntaxMode::compatible, SyntaxMode::smtlib26}) {
        Session other(mode);
        other.execute(mode == SyntaxMode::compatible ? "(set-logic QF_LIA)" : "(set-logic ALL)");
        other.execute("(declare-const x Int)(assert (= x 1))(assert (= (* 2 (+ x x)) 4))");
        assert(other.execute("(check-sat)").back().text == "sat");
    }
}

void deep_lia_assertions() {
    Session s(SyntaxMode::smtlib26);
    s.execute("(set-option :produce-models true)(set-logic QF_LIA)(declare-const x Int)(assert (= x 7))(check-sat)");
    const auto spine = [](std::string leaf, std::size_t n) {
        std::string text = "(assert ";
        for (std::size_t i = 0; i < n; ++i) text += "(let ((local x)) ";
        return text + leaf + std::string(n + 1, ')');
    };
    for (const char* invalid : {"(= local true)", "1", "(ite true true missing)", "(= x x) false",
                                "(let ((s true) (t s)) t)", "(let ((t x) (t x)) true)"}) {
        assert(rejects(s, spine(invalid, 2200)).category() != ErrorCategory::resource_limit);
        assert(s.execute("(get-value (x))").back().text == "((x 7))");
    }
    for (const char* invalid : {"(= (* 1 local) x)", "(= (* 2 (+ x x)) x)", "(= (* 1 2) x)",
                                "(let ((x x)) (= (* x 1) x))", "(forall ((y Int)) true)"})
        assert(rejects(s, spine(invalid, 2200)).category() == ErrorCategory::semantic);
    auto assertion = spine("(= (* x (- 2)) (* 2 x))", 2200);
    try { s.execute(assertion, Limits{}); assert(false); }
    catch (const Error& e) { assert(e.category() == ErrorCategory::resource_limit); }
    assert(s.execute("(push 1)" + assertion + "(check-sat)").back().text == "unknown");
    assert(s.execute("(get-info :all-statistics)").back().text == "(:assertion-count 2)");
    assert(s.execute("(assert false)(check-sat)").back().text == "unsat");
    assert(s.execute("(pop 1)(check-sat)").back().text == "sat");
    assert(rejects(s, spine("true", 5000)).category() == ErrorCategory::resource_limit);
    assert(s.execute(assertion + "(reset-assertions)(check-sat)").back().text == "sat");
    Session restricted(SyntaxMode::smtlib26);
    restricted.execute("(set-option :produce-assertions true)(set-logic QF_LIA)");
    assert(rejects(restricted, assertion).category() == ErrorCategory::resource_limit);
    assert(restricted.execute("(get-assertions)").back().text == "()");
}

void scalar_query_payloads() {
    Session s(SyntaxMode::smtlib26);
    s.execute("(set-option :produce-models true)(set-option :produce-assignments true)(set-logic ALL)"
              "(declare-const x Int)(assert (= x (- 18446744073709551616)))"
              "(declare-const p Bool)(assert p)"
              "(define-fun ordinary () Bool (! (< x 0) :named negative))"
              "(assert (= (_ bv0 1) (! #b0 :named bv0)))");
    assert(s.execute("(check-sat)").back().text == "sat");
    const auto model = s.execute("(get-model)").back();
    const auto& bindings = std::get<ScalarModelResponse>(model.payload).bindings;
    assert(bindings.size() == 2 && bindings.at("p").width == 0 && bindings.at("p").value == 1);
    assert(bindings.at("x").width == -1 && bindings.at("x").value == Integer("-18446744073709551616"));
    const auto mixed = s.execute("(get-value (((_ zero_extend 128) bv0) negative x))").back();
    const auto& values = std::get<ScalarValuesResponse>(mixed.payload).bindings;
    assert(values[0].second.width == 129 && values[0].second.value == 0);
    assert(values[1].second.width == 0 && values[1].second.value == 1);
    assert(values[2].second.value == bindings.at("x").value);
    // Ordinary definitions and non-Boolean labels are not assignment entries.
    assert(s.execute("(get-assignment)").back().text == "((negative true))");
}

void recursive_definitions_and_sorts() {
    Session bv(SyntaxMode::smtlib26);
    bv.execute("(set-option :produce-models true)(set-logic QF_BV)"
               "(define-sort Second (A B) B)(define-sort Word () (_ BitVec 8))"
               "(define-sort First (X Y) (Second Y X))"
               "(declare-fun x () (First Word Bool))"
               "(define-fun inc ((v (Second Bool Word))) Word ((as bvadd Word) (as v Word) #x01))"
               "(assert (= ((as inc Word) x) (as (_ bv0 8) Word)))(check-sat)");
    assert(bv.execute("(get-value (x))").back().text == "((x #b11111111))");
    assert(rejects(bv, "(assert ((as = Word) x x))").category() == ErrorCategory::semantic);
    assert(rejects(bv, "(assert (as x Bool))").category() == ErrorCategory::semantic);
    assert(bv.execute("(get-value (((as (_ extract 0 0) (_ BitVec 1)) x)))").back().text
           == "((((as (_ extract 0 0) (_ BitVec 1)) x) #b1))");
    bv.execute("(assert (! (= (as x Word) x) :named Word))(assert Word)");
    // Even an unused actual parameter must be a well-formed sort.
    assert(rejects(bv, "(define-sort Bad () (Second Missing Word))").category() == ErrorCategory::semantic);
    bv.execute("(define-sort Wide () (_ BitVec 4097))");
    assert(rejects(bv, "(declare-const tooWide Wide)").category() == ErrorCategory::unsupported);
    bv.execute("(declare-const fits (Second Wide Bool))");
    bv.execute("(push 1)(define-sort Bad () Bool)(declare-const flag Bad)(assert flag)(pop 1)");
    assert(rejects(bv, "(declare-const flag Bad)").category() == ErrorCategory::semantic);
    assert(bv.execute("(check-sat)").back().text == "sat");
    Session lia(SyntaxMode::smtlib26);
    lia.execute("(set-logic QF_LIA)(define-sort I () Int)(define-sort Id (T) T)"
                "(declare-const x (Id I))(assert (< x 3))(assert (> x 2))");
    assert(lia.execute("(check-sat)").back().text == "unsat");
    assert(rejects(lia, "(define-sort Int () Bool)").category() == ErrorCategory::semantic);

    Session s;
    s.execute("(set-option :produce-models true)"
              "(declare-sort U 0)(declare-sort Box 1)"
              "(define-sort Id (T) T)(define-sort B () (Id Bool))"
              "(declare-const p B)");
    assert(rejects(s, "(declare-sort |U| 1)").category() == ErrorCategory::semantic);
    assert(rejects(s, "(declare-sort Huge 129)").category() == ErrorCategory::resource_limit);
    s.execute("(declare-sort Max 128)");
    assert(rejects(s, "(declare-const bad (Box Bool))").category() == ErrorCategory::unsupported);
    assert(rejects(s, "(declare-const bad (Id Bool Bool))").category() == ErrorCategory::semantic);
    assert(rejects(s, "(define-sort Broken (T T) T)").category() == ErrorCategory::semantic);
    assert(rejects(s, "(define-sort Broken () Missing)").category() == ErrorCategory::semantic);
    assert(rejects(s, "(define-sort Cycle () Cycle)").category() == ErrorCategory::semantic);
    s.execute("(push 1)(define-sort Temp () Bool)(declare-const q Temp)(pop 1)");
    assert(rejects(s, "(declare-const q Temp)").category() == ErrorCategory::semantic);
    assert(rejects(s, "(declare-datatype D ((d)))").category() == ErrorCategory::unsupported);
    s.execute("(declare-sort Pair 2)(define-sort Dup0 (T) (Pair T T))");
    for (unsigned i = 1; i <= 3; ++i) {
        const auto previous = "Dup" + std::to_string(i - 1);
        s.execute("(define-sort Dup" + std::to_string(i) + " (T) (" + previous + " (" + previous + " T)))");
    }
    assert(rejects(s, "(define-sort Dup4 (T) (Dup3 (Dup3 T)))").category() == ErrorCategory::resource_limit);
    s.execute("(define-sort Dup4 () Bool)");
    assert(rejects(s, "(define-fun-rec bad ((x Bool)) Bool (ite x true missing))").category()
           == ErrorCategory::semantic);
    assert(rejects(s, "(define-fun-rec bad ((x Bool)) Bool (bad true false))").category()
           == ErrorCategory::semantic);
    s.execute("(define-fun-rec f ((x Bool)) Bool (ite x true (f true)))"
              "(assert (f false))(assert p)");
    assert(s.execute("(check-sat)").back().text == "sat");
    assert(s.execute("(get-value ((f false)))").back().text == "(((f false) true))");
    assert(parse(s.execute("(get-model)").back().text).front().children.size() == 1);
    assert(rejects(s, "(assert (f (ite true true missing)))").category() == ErrorCategory::semantic);
    assert(s.last_result().status == CheckResult::sat);
    assert(rejects(s, "(define-fun-rec g ((x Bool)) Bool x)").category() == ErrorCategory::unsupported);
    assert(rejects(s, "(define-fun g () Bool true)").category() == ErrorCategory::unsupported);
    s.execute("(reset)");
    s.execute("(define-fun-rec loop ((x Bool)) Bool (loop x))");
    assert(rejects(s, "(assert (loop true))").category() == ErrorCategory::resource_limit);
    assert(s.execute("(check-sat)").back().text == "unknown");
    s.execute("(reset)");
    assert(rejects(s, "(declare-const x B)").category() == ErrorCategory::semantic);
    Session global;
    global.execute("(set-option :global-declarations true)(push 1)"
                   "(define-sort B () Bool)(pop 1)(declare-const x B)(reset-assertions)"
                   "(declare-const y B)");
    assert(global.execute("(check-sat)").back().text == "sat");
    Session bounded;
    bounded.execute("(push 1)(define-fun-rec t ((x Bool)) Bool (ite x true (t true)))"
                    "(assert (not (t false)))");
    assert(bounded.execute("(check-sat)").back().text == "unsat");
    bounded.execute("(pop 1)");
    assert(rejects(bounded, "(assert (t true))").category() == ErrorCategory::semantic);
    assert(bounded.execute("(check-sat)").back().text == "sat");
    Session capture;
    // First-level sort declarations survive reset-assertions, so use a fresh
    // name for the second declaration instead of redefining Alias.
    capture.execute("(define-sort Alias (T) T)(define-sort A () (Alias Bool))"
                    "(reset-assertions)(define-sort Other () Bool)"
                    "(declare-const x Other)");
    assert(capture.execute("(check-sat)").back().text == "sat");

}

void standalone_error_behavior() {
    Session session;
    const auto behavior = [&] {
        const auto response = session.execute("(get-info :error-behavior)").back();
        assert(response.text == "(:error-behavior continued-execution)");
        assert(std::get<InfoResponse>(response.payload).value == "continued-execution");
    };
    behavior();
    session.execute("(declare-const x Bool)(assert x)(check-sat)");
    for (const auto& test : {std::pair<const char*, ErrorCategory>{"(assert #xG)", ErrorCategory::lexical},
                             {"(assert)", ErrorCategory::syntax},
                             {"(pop 1)", ErrorCategory::semantic},
                             {"(get-info :missing)", ErrorCategory::unsupported},
                             {"(push 1025)", ErrorCategory::resource_limit}}) {
        assert(rejects(session, test.first).category() == test.second);
        assert(!session.exited());
        behavior();
        assert(session.execute("(check-sat)").back().text == "sat");
    }
    assert(rejects(session, "(push 1)(pop 2)(assert false)").category() == ErrorCategory::semantic);
    session.execute("(pop 1)");
    assert(session.execute("(check-sat)").back().text == "sat");
    session.execute("(reset)");
    behavior();
    session.execute("(exit)");
    assert(session.exited());
    assert(rejects(session, "(get-info :error-behavior)").category() == ErrorCategory::semantic);
}

SExpr one(std::string_view text) {
    auto expressions = parse(text);
    assert(expressions.size() == 1);
    return std::move(expressions.front());
}

void command_state_and_diagnostics() {
    Session session;
    assert(rejects(session, "(set-logic Missing)").span().begin.offset == 11);
    assert(rejects(session, "(set-option :print-success |true|)").category() == ErrorCategory::syntax);
    assert(rejects(session, "(define-fun bad ((x Bool)) Bool (forall x x))").category()
           == ErrorCategory::syntax);
    const auto info = session.execute("(set-option :produce-models true)"
                                      "(set-info :smt-lib-version 2.60) (set-info :note (let :example))"
                                      "(set-option :print-success true) (set-logic |QF_UF|)");
    assert(info.size() == 2 && info[0].kind == ResponseKind::success && info[1].text == "success");

    auto reply = session.execute("(declare-const p |Bool|) (assert p) (check-sat) (get-value (|p|))");
    assert(std::get<CheckResult>(reply[2].payload) == CheckResult::sat);
    assert(std::get<ValuesResponse>(reply[3].payload).bindings[0].value);
    assert(rejects(session, R"((set-option :produce-models false))").span().begin.offset == 12);
    // A :named attribute without a symbol is a syntax error, not an opaque
    // unsupported-term failure.
    assert(rejects(session, R"((assert (! p :named)))").category() == ErrorCategory::syntax);
    assert(rejects(session, "(definitely-not-a-command)").category() == ErrorCategory::syntax);
    assert(rejects(session, "(get-value ())").category() == ErrorCategory::syntax);
    assert(rejects(session, "(push 1025)").category() == ErrorCategory::resource_limit);
    assert(rejects(session, "(push 184467440737095516161)").category() == ErrorCategory::resource_limit);
    assert(rejects(session, "(pop 1)").span().begin.offset == 5);
    session.execute("(set-info :status |unsat|) (push 0) (pop 0)");
    assert(session.last_result().status == CheckResult::sat && session.last_result().model.at("p"));

    // Dispatch errors stop the batch, retaining successful preceding commands.
    const auto bad = rejects(session, "(push 1) (declare-const q Bool) (assert ()) (assert false)");
    assert(bad.category() == ErrorCategory::syntax && bad.span().begin.offset == 40);
    assert(session.execute("(assert q) (check-sat)").back().text == "sat");
    session.execute("(pop 1)");
    rejects(session, "(assert q)");
    rejects(session, "(get-model)");
    assert(session.last_result().model.empty());

    // Lexing and concrete parsing still complete before any dispatch.
    assert(rejects(session, "(declare-const r Bool) (").category() == ErrorCategory::syntax);
    rejects(session, "(assert r)");
    const auto ended = session.execute("(reset) (get-option :print-success) (set-logic ALL) (exit)");
    assert(ended.size() == 2 && ended[0].text == "success" && ended[1].text == "false");
    assert(session.exited());
    rejects(session, "(check-sat)");
}

void assumptions_and_resets() {
    Session session;
    session.execute("(set-option :produce-models true)"
                    "(set-option :global-declarations true) (set-option :interactive-mode true)"
                    "(set-option :produce-assertions true)"
                    "(set-option :produce-unsat-assumptions true) (declare-const p Bool)"
                    "(push 1) (define-fun alias () Bool |p|) (assert (not p))");
    auto replies = session.execute("(get-option :produce-assertions) (get-assertions)"
                                   "(check-sat-assuming (|alias|)) (get-unsat-assumptions)");
    assert(std::get<OptionResponse>(replies[0].payload).value);
    assert(replies[1].text == "((not p))");
    assert(std::get<CheckResult>(replies[2].payload) == CheckResult::unsat);
    assert(replies[3].text == "(|alias|)");
    assert(std::get<UnsatAssumptionsResponse>(replies[3].payload).assumptions[0].atom == "|alias|");
    rejects(session, "(check-sat-assuming (alias missing))");
    // A failed command preserves the previous unsat result.
    assert(session.execute("(get-unsat-assumptions)").back().text == "(|alias|)");
    // Arbitrary Boolean terms are valid assumptions, not just literals.
    assert(session.execute("(check-sat-assuming ((or p alias)))").back().text == "unsat");
    assert(session.execute("(get-unsat-assumptions)").back().text == "((or p alias))");

    session.execute("(pop 1)");
    rejects(session, "(get-unsat-assumptions)");
    replies = session.execute("(get-assertions) (check-sat-assuming (alias)) (get-model)");
    assert(replies[0].text == "()" && replies[1].text == "sat");
    const auto& model = std::get<ModelResponse>(replies[2].payload).bindings;
    assert(model.size() == 1 && model.at("p"));
    rejects(session, "(get-unsat-assumptions)");

    assert(session.execute("(assert false) (check-sat)").back().text == "unsat");
    assert(session.execute("(get-unsat-assumptions)").back().text == "()");
    replies = session.execute("(check-sat-assuming ()) (get-unsat-assumptions)"
                              "(reset-assertions) (get-assertions) (check-sat-assuming (alias))");
    assert(replies[0].text == "unsat" && replies[1].text == "()" && replies[2].text == "()"
           && replies[3].text == "sat");
    rejects(session, "(set-logic ALL)");
    session.execute("(reset) (set-option :produce-models false) (check-sat)");
    assert(session.last_result().status == CheckResult::sat && session.last_result().model.empty());
    rejects(session, "(get-model)");
    rejects(session, "(get-value (true))");
    rejects(session, "(get-assertions)");
    rejects(session, "(assert alias)");
    rejects(session, "(assert p)");

    Session limited(0);
    rejects(limited, "(get-info :reason-unknown)");
    replies = limited.execute("(declare-const p Bool) (check-sat) (get-info :reason-unknown)");
    assert(replies[0].text == "unknown" && replies[1].text == "(:reason-unknown incomplete)");
    rejects(limited, "(get-model)");
    limited.execute("(reset-assertions)");
    rejects(limited, "(get-info :reason-unknown)");
    // The first-level declaration survives, so the zero-variable cap still
    // makes the following check inconclusive.
    assert(limited.execute("(check-sat)").back().text == "unknown");
}

void model_production_default_and_boundaries() {
    for (const char* logic : {"QF_UF", "QF_BV"}) {
        Session session;
        assert(session.execute("(get-option :produce-models)").back().text == "false");
        for (const char* query : {"(get-model)", "(get-value (true))"}) {
            const auto error = rejects(session, query);
            assert(error.category() == ErrorCategory::semantic);
            assert(std::string(error.what()).find(":produce-models true") != std::string::npos);
        }
        session.execute("(set-logic " + std::string(logic) + ")(declare-const p Bool)(assert p)");
        assert(session.execute("(check-sat)").back().text == "sat");
        assert(rejects(session, "(get-model)").category() == ErrorCategory::semantic);
        assert(rejects(session, "(get-value (p))").category() == ErrorCategory::semantic);
        assert(session.execute("(check-sat)").back().text == "sat");
        rejects(session, "(set-option :produce-models true)");
        session.execute("(reset)");
        assert(session.execute("(get-option :produce-models)").back().text == "false");
        session.execute("(set-option :produce-models true)(set-logic " + std::string(logic) + ")");
        for (const char* query : {"(get-model)", "(get-value (true))"}) {
            const auto error = rejects(session, query);
            assert(error.category() == ErrorCategory::semantic);
            assert(std::string(error.what()).find("current sat or unknown result") != std::string::npos);
        }
        assert(session.execute("(declare-const p Bool)(assert p)(check-sat)(get-value (p))")
                   .back().text == "((p true))");
        assert(session.execute("(get-model)").back().kind == ResponseKind::model);
        session.execute("(reset-assertions)");
        assert(session.execute("(get-option :produce-models)").back().text == "true");
        assert(rejects(session, "(get-model)").category() == ErrorCategory::semantic);
        session.execute("(assert false)(check-sat)");
        assert(rejects(session, "(get-value (true))").category() == ErrorCategory::semantic);
        session.execute("(reset)");
        assert(session.execute("(get-option :produce-models)").back().text == "false");
    }
    Session limited(0);
    limited.execute("(set-option :produce-models true)(declare-const p Bool)(check-sat)");
    assert(limited.last_result().status == CheckResult::unknown);
    assert(limited.last_result().model.empty());
    assert(limited.execute("(get-value (p))").back().text == "((p false))");
    assert(limited.execute("(get-value (p))").back().text == "((p false))");

    Session assignment;
    assignment.execute("(set-option :produce-assignments true)(declare-const p Bool)"
                       "(assert p)(assert (! p :named n))(check-sat)");
    assert(assignment.execute("(get-assignment)").back().text == "((n true))");
    assert(!std::get<OptionResponse>(assignment.execute("(get-option :produce-models)")
                                        .back().payload).value);
}

void options_that_gate_queries_are_independent() {
    // :interactive-mode is the historical name for :produce-assertions.
    Session session;
    session.execute("(set-option :interactive-mode true)");
    assert(std::get<OptionResponse>(session.execute("(get-option :interactive-mode)").back().payload).value);
    assert(std::get<OptionResponse>(session.execute("(get-option :produce-assertions)").back().payload).value);
    assert(session.execute("(get-assertions)").back().text == "()");
    session.execute("(set-option :produce-assertions false)");
    assert(session.execute("(get-option :interactive-mode)").back().text == "false");
    rejects(session, "(get-assertions)");
    rejects(session, "(get-unsat-assumptions)");
    session.execute("(set-option :produce-assertions true) (assert true)");
    assert(session.execute("(get-assertions)").back().text == "(true)");
    // The three production options are recognized and reported as disabled.
    for (const char* option : {":produce-proofs", ":produce-assignments", ":produce-unsat-cores"})
        assert(!std::get<OptionResponse>(session.execute("(get-option " + std::string(option) + ")")
                                             .back().payload).value);
    // In compatibility mode (no set-logic) a production option may change
    // until the first check command moves the session out of start mode.
    session.execute("(set-option :produce-proofs true)");
    assert(std::get<OptionResponse>(session.execute("(get-option :produce-proofs)")
                                        .back().payload).value);
    session.execute("(check-sat)");
    const auto late = rejects(session, "(set-option :produce-proofs false)");
    assert(late.category() == ErrorCategory::semantic
           && std::string(late.what()).find("start mode") != std::string::npos);
    rejects(session, "(set-option :interactive-mode |true|)");
}

void repeated_commands_and_exit() {
    for (auto logic : {"QF_UF", "QF_BV"}) {
        Session session;
        session.execute("(set-option :produce-models true)(set-option :print-success true)(set-logic " + std::string(logic) +
                        ")(declare-const x Bool)(assert x)");
        const auto values = [&] { return session.execute("(get-value (x))").back().text; };
        assert(session.execute("(check-sat)(check-sat)").back().text == "sat");
        for (auto bad : {"(set-logic QF_UF)", "(declare-const |x| Bool)",
                         "(assert false extra)", "(check-sat-assuming (x missing))",
                         "(get-value (missing))", "(pop 1)", "(push 1025)", "(exit extra)"}) {
            rejects(session, bad);
            assert(!session.exited() && values() == "((x true))");
        }
        const auto second = rejects(session, "(set-logic QF_UF)");
        assert(second.category() == ErrorCategory::semantic
               && std::string(second.what()) == "logic has already been set");
        session.execute("(push 0)(pop 0)(set-info :status unsat)");
        assert(values() == "((x true))");
        session.execute("(reset-assertions)(reset-assertions)");
        rejects(session, "(get-model)");
        // First-level declarations survive reset-assertions: x is still in
        // scope, while its assertion and the previous model are gone.
        session.execute("(assert x)(check-sat)");
        assert(values() == "((x true))");
        const auto later = rejects(session, "(exit)(reset)");
        assert(later.span().begin.offset == 6);
        assert(session.exited() && session.last_result().status == CheckResult::unknown
               && session.last_result().model.empty() && !session.last_bv_result()
               && session.encoded_assertion_count() == 0);
        rejects(session, "(exit)");
        rejects(session, "(reset)");
        assert(rejects(session, "(get-info :name)").category() == ErrorCategory::semantic);
        assert(session.execute("; no command\n").empty());
    }
}

void check_assumptions_do_not_survive_a_new_result() {
    for (auto logic : {"QF_UF", "QF_BV"}) {
        Session session;
        session.execute("(set-option :produce-models true)"
                        "(set-option :produce-unsat-assumptions true)(set-logic " +
                        std::string(logic) + ")(declare-const x Bool)(assert x)");
        assert(session.execute("(check-sat-assuming ((not x)))(get-unsat-assumptions)")
                   .back().text == "((not x))");
        rejects(session, "(check-sat-assuming ((not x) missing))");
        assert(session.execute("(get-unsat-assumptions)").back().text == "((not x))");
        assert(session.execute("(check-sat-assuming ())(get-value (x))").back().text == "((x true))");
        rejects(session, "(get-unsat-assumptions)");
        session.execute("(assert (not x))");
        rejects(session, "(get-model)");
        assert(session.last_result().model.empty() && !session.last_bv_result());
        assert(session.execute("(check-sat)").back().text == "unsat");
        assert(session.execute("(get-unsat-assumptions)").back().text == "()");
        assert(session.execute("(check-sat-assuming ())(get-unsat-assumptions)").back().text == "()");
    }
}

void unsupported_queries_preserve_results() {
    for (const auto* logic : {"QF_UF", "QF_BV"}) {
        Session session;
        session.execute("(set-option :produce-models true)"
                        "(set-option :produce-unsat-assumptions true)(set-logic "
                        + std::string(logic) + ")(declare-const x Bool)(assert x)(check-sat)");
        // A disabled production option yields a semantic diagnostic; an
        // unknown info keyword yields an unsupported one.
        for (const auto* query : {"(get-assignment)", "(get-unsat-core)", "(get-proof)"}) {
            assert(rejects(session, query).category() == ErrorCategory::semantic);
            assert(session.execute("(get-value (x))").back().text == "((x true))");
        }
        assert(rejects(session, "(get-info :missing)").category() == ErrorCategory::unsupported);
        assert(rejects(session, "(get-proof extra)").category() == ErrorCategory::syntax);
        assert(!std::get<OptionResponse>(session.execute("(get-option :produce-proofs)")
                                             .back().payload).value);
        assert(session.execute("(get-info :error-behavior)").back().text
               == "(:error-behavior continued-execution)");
        assert(session.execute("(check-sat-assuming ((not x)))(get-unsat-assumptions)")
                   .back().text == "((not x))");
        assert(rejects(session, "(get-unsat-core)").category() == ErrorCategory::semantic);
        assert(session.execute("(get-unsat-assumptions)").back().text == "((not x))");
        assert(session.execute("(check-sat)").back().text == "sat");
        assert(rejects(session, "(get-unsat-assumptions)").category() == ErrorCategory::semantic);
        assert(session.execute("(get-value (x))").back().text == "((x true))");
    }
}

void model_definitions_are_complete_and_capture_free() {
    Session session;
    session.execute("(set-option :produce-models true)(declare-const x Bool)(assert x)"
                    "(define-fun original () Bool x)"
                    "(define-fun capture ((x Bool)) Bool (and original x))"
                    "(define-fun |with space| ((|let| Bool)) Bool (not |let|))"
                    "(check-sat)");
    const auto response = session.execute("(get-model)").back();
    assert(response.kind == ResponseKind::model);
    const auto& payload = std::get<ModelResponse>(response.payload);
    assert(payload.bindings.at("x") && payload.definitions.size() == 3);
    assert(payload.definitions[0].name == "capture" && print(payload.definitions[0].body) == "(and true x)");
    assert(payload.definitions[1].name == "original" && print(payload.definitions[1].body) == "true");
    assert(payload.definitions[2].name == "with space" && print(payload.definitions[2].body) == "(not |let|)");
    const auto model = parse(response.text);
    assert(model.size() == 1 && model[0].is_list && model[0].children.size() == 1);
    for (const auto& definition : model[0].children) make_command(definition);
    assert(session.execute("(get-value ((capture false) (capture true)))").back().text
           == "(((capture false) false) ((capture true) true))");
    session.execute("(push 1)(define-fun temporary () Bool false)(check-sat)");
    assert(std::get<ModelResponse>(session.execute("(get-model)").back().payload).definitions.size() == 4);
    session.execute("(pop 1)(check-sat)");
    assert(std::get<ModelResponse>(session.execute("(get-model)").back().payload).definitions.size() == 3);
}

// Rebuild the CNF and certificate from a solver-specific proof response and
// check it with the independent checker, exactly as a consumer would.
CnfRefutation parse_proof(const std::string& text) {
    const auto root = parse(text).front();
    assert(root.is_list && root.children.size() == 2 && root.children[0].atom == "proof");
    const auto& ref = root.children[1];
    assert(ref.is_list && ref.children.size() == 4 && ref.children[0].atom == "cnf-refutation");
    assert(ref.children[1].children.size() == 2 && ref.children[1].children[0].atom == "variables");
    CnfRefutation out;
    out.variables = static_cast<std::size_t>(std::stoul(ref.children[1].children[1].atom));
    assert(ref.children[2].children[0].atom == "clauses");
    for (std::size_t i = 1; i < ref.children[2].children.size(); ++i) {
        std::vector<int> clause;
        for (const auto& pair : ref.children[2].children[i].children) {
            assert(pair.is_list && pair.children.size() == 2);
            const auto var = std::stoi(pair.children[0].atom);
            assert(pair.children[1].atom == "true" || pair.children[1].atom == "false");
            clause.push_back(pair.children[1].atom == "true" ? var : -var);
        }
        out.clauses.push_back(std::move(clause));
    }
    assert(ref.children[3].children[0].atom == "preorder");
    for (std::size_t i = 1; i < ref.children[3].children.size(); ++i)
        out.certificate.preorder.push_back(std::stoi(ref.children[3].children[i].atom));
    return out;
}

void conformance_queries() {
    // The seven standard info flags, plus the deliberately retained
    // implementation-specific :smt-lib-version and :status answers.
    Session info;
    const auto infos = info.execute(
        "(get-info :name)(get-info :version)(get-info :authors)"
        "(get-info :error-behavior)(get-info :smt-lib-version)"
        "(set-info :status sat)(get-info :status)");
    // set-info emits no reply unless :print-success is enabled.
    assert(infos.size() == 6);
    assert(infos[0].text == "(:name \"SMTLIB2\")");
    assert(infos[1].text == "(:version \"0.1.0\")");
    assert(infos[2].text == "(:authors \"Libstone\")");
    assert(infos[3].text == "(:error-behavior continued-execution)");
    assert(infos[4].text == "(:smt-lib-version 2.6)");
    assert(infos[5].text == "(:status sat)");
    assert(rejects(info, "(get-info :all-statistics)").category() == ErrorCategory::semantic);
    info.execute("(check-sat)");
    assert(info.execute("(get-info :all-statistics)").back().text == "(:assertion-count 0)");
    info.execute("(set-info :status |unsat|)");
    assert(info.execute("(get-info :status)").back().text == "(:status unsat)");
    info.execute("(reset)");
    assert(rejects(info, "(get-info :status)").category() == ErrorCategory::semantic);
    assert(rejects(info, "(get-info :reason-unknown)").category() == ErrorCategory::semantic);
    assert(info.execute("(get-info :assertion-stack-levels)").back().text
           == "(:assertion-stack-levels 0)");
    info.execute("(push 2)(pop 1)");
    assert(info.execute("(get-info :assertion-stack-levels)").back().text
           == "(:assertion-stack-levels 1)");
    info.execute("(reset-assertions)");
    assert(info.execute("(get-info :assertion-stack-levels)").back().text
           == "(:assertion-stack-levels 0)");

    // :named annotations drive assignments, cores and proofs; annotations are
    // peeled for execution but retained by get-assertions.
    Session session;
    const auto replies = session.execute(
        "(set-option :produce-models true)(set-option :produce-assignments true)"
        "(set-option :produce-unsat-cores true)"
        "(set-option :produce-proofs true)(set-option :produce-assertions true)"
        "(declare-const p Bool)(declare-const q Bool)"
        "(assert (! p :named a))"
        "(assert (! (and q (! p :named inner)) :named b))"
        "(check-sat)(get-assignment)(get-assertions)");
    assert(replies[0].text == "sat");
    assert(replies[1].kind == ResponseKind::assignment);
    assert(replies[1].text == "((a true) (b true) (inner true))");
    assert(std::get<AssignmentResponse>(replies[1].payload).bindings.size() == 3);
    assert(replies[2].text
           == "((! p :named a) (! (and q (! p :named inner)) :named b))");

    const auto unsat = session.execute(
        "(push 1)(assert (! (not p) :named c))(check-sat)(get-unsat-core)(get-proof)");
    assert(unsat[0].text == "unsat");
    // Bounded deletion rechecks drop the redundant named assertion `a`:
    // `(and q p)` together with `(not p)` is already unsatisfiable.
    assert(unsat[1].kind == ResponseKind::unsat_core && unsat[1].text == "(b c)");
    assert(std::get<UnsatCoreResponse>(unsat[1].payload).names.size() == 2);
    assert(unsat[2].kind == ResponseKind::proof);
    assert(std::get<ProofResponse>(unsat[2].payload).independently_checked);
    const auto proof = parse_proof(unsat[2].text);
    assert(check_unsat_certificate(proof));
    const auto replay = BoolSolver().check_certified_ex({"p", "q"}, parse("p (and q p) (not p)"));
    assert(replay.variables == proof.variables && replay.clauses == proof.clauses);
    // Malformed inputs are rejected: an empty tree, and literals outside the
    // declared variable range.
    const UnsatCertificate empty;
    assert(!check_unsat_certificate(proof.variables, proof.clauses, empty));
    assert(!check_unsat_certificate(0, proof.clauses, proof.certificate));
    // A sat result no longer admits an assignment, core or proof query.
    assert(rejects(session, "(get-assignment)").category() == ErrorCategory::semantic);
    session.execute("(pop 1)(check-sat)");
    assert(session.execute("(get-assignment)").back().text
           == "((a true) (b true) (inner true))");

    // Annotations inside arbitrary term positions are collected, and a core
    // with no named assertions is empty rather than fabricated.
    Session nested;
    const auto nested_replies = nested.execute(
        "(set-option :produce-models true)(set-option :produce-assignments true)(declare-const p Bool)"
        "(assert (let ((z (! p :named in_let))) z))(check-sat)(get-assignment)");
    assert(nested_replies[0].text == "sat"
           && nested_replies[1].text == "((in_let true))");
    Session noname;
    noname.execute("(set-option :produce-unsat-cores true)(assert false)(check-sat)");
    assert(noname.execute("(get-unsat-core)").back().text == "()");

    // Duplicate names are rejected before the assertion commits.
    Session duplicate;
    duplicate.execute("(set-option :produce-assertions true)(declare-const p Bool)"
                      "(assert (! p :named a))");
    assert(rejects(duplicate, "(assert (! p :named a))").category() == ErrorCategory::semantic);
    assert(duplicate.execute("(get-assertions)").back().text == "((! p :named a))");

    // QF_BV reports named Boolean terms, skips named bit-vector terms, and
    // has no proof production.
    Session bv;
    const auto bv_replies = bv.execute(
        "(set-option :produce-models true)(set-option :produce-assignments true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 2))(declare-const p Bool)"
        "(assert (! (bvult x #b01) :named lt))"
        "(assert (! p :named flag))"
        "(assert (! (= x #b00) :named zero))"
        "(check-sat)(get-assignment)");
    assert(bv_replies[0].text == "sat"
           && bv_replies[1].text == "((lt true) (flag true) (zero true))");
    Session bv_proof;
    bv_proof.execute("(set-option :produce-proofs true)(set-logic QF_BV)"
                     "(declare-const x (_ BitVec 2))(assert (= x #b00))(assert (= x #b01))"
                     "(check-sat)");
    assert(std::get<ProofResponse>(bv_proof.execute("(get-proof)").back().payload).independently_checked);
}

void closed_conformance_holes() {
    // D3: arbitrary Boolean terms are valid assumptions, including compound
    // formulas and QF_BV comparisons.
    Session assumptions;
    assumptions.execute("(set-option :produce-unsat-assumptions true)"
                        "(declare-const p Bool)(declare-const q Bool)");
    assert(assumptions.execute("(check-sat-assuming (p q (not p)))").back().text == "unsat");
    // D5: bounded deletion rechecks remove the redundant assumption q.
    const auto reduced = assumptions.execute("(get-unsat-assumptions)").back();
    assert(reduced.text == "(p (not p))");
    assert(std::get<UnsatAssumptionsResponse>(reduced.payload).assumptions.size() == 2);
    assert(assumptions.execute("(check-sat-assuming ((=> p q) (not q) p))").back().text
           == "unsat");
    Session bv_assumptions;
    bv_assumptions.execute("(set-logic QF_BV)(declare-const x (_ BitVec 2))"
                           "(declare-const p Bool)");
    assert(bv_assumptions.execute("(check-sat-assuming ((bvult x #b01) p (not p)))")
               .back().text == "unsat");

    // D13: :verbosity and :random-seed accept numerals and are reported back.
    Session options;
    const auto numeric = options.execute(
        "(set-option :verbosity 2)(set-option :random-seed 12345)"
        "(get-option :verbosity)(get-option :random-seed)");
    assert(numeric.size() == 2 && numeric[0].text == "2" && numeric[1].text == "12345");
    assert(std::get<OptionResponse>(numeric[0].payload).text == "2");
    assert(rejects(options, "(set-option :verbosity true)").category() == ErrorCategory::syntax);
    assert(rejects(options, "(set-option :random-seed -1)").category() == ErrorCategory::syntax);
    Session unset;
    assert(unset.execute("(get-option :verbosity)").back().text == "0");
    assert(unset.execute("(get-option :random-seed)").back().text == "0");
    Session late;
    late.execute("(assert true)(set-option :verbosity 1)(set-option :random-seed 7)");
    assert(late.execute("(get-option :verbosity)").back().text == "1");
    assert(late.execute("(get-option :random-seed)").back().text == "7");
    late.execute("(check-sat)");
    assert(rejects(late, "(set-option :random-seed 8)").category() == ErrorCategory::semantic);
    late.execute("(set-option :verbosity 2)");
    assert(late.execute("(get-option :verbosity)").back().text == "2");

    // D10: script-level QF_BV checks reach the bit-blasted backend above 16
    // referenced bits instead of returning unknown.
    Session wide;
    const auto wide_replies = wide.execute(
        "(set-option :produce-models true)(set-logic QF_BV)(declare-const x (_ BitVec 20))"
        "(assert (= x (_ bv1048575 20)))(check-sat)(get-model)");
    assert(wide_replies[0].text == "sat");
    assert(wide_replies[1].text.find("#b11111111111111111111") != std::string::npos);
}

void scoped_boolean_terms() {
    Session session;
    session.execute("(set-option :produce-models true)(declare-const x Bool) (assert x)"
                    "(define-fun capture ((a Bool)) Bool (and a x))"
                    "(define-fun pass ((x Bool)) Bool (capture x))"
                    "(assert (let ((x false) (y |x|)) (and (not x) y (capture true))))"
                    "(assert (not (pass false)))"
                    "(assert (let ((x false)) (let ((y x) (x |x|)) (not (or x y)))))");
    assert(session.execute("(check-sat)").back().text == "sat");
    assert(rejects(session, "(assert (let ((p true) (|p| false)) p))").span().begin.offset == 24);
    assert(rejects(session, "(assert (let ((a true) (b a)) b))").span().begin.offset == 26);
    assert(rejects(session, "(assert (let ((|true| false)) true))").span().begin.offset == 15);
    assert(rejects(session, "(define-fun replace ((|not| Bool)) Bool |not|)").span().begin.offset == 22);
    rejects(session, "(assert (replace true))");
    rejects(session, "(assert (let ((capture true)) (capture false)))");
    rejects(session, "(define-fun bad ((p Bool) (|p| Bool)) Bool p)");
    rejects(session, "(define-fun rec ((p Bool)) Bool (rec p))");
    assert(session.last_result().status == CheckResult::sat);
    session.execute("(push 1) (define-fun scoped () Bool x) (assert scoped) (pop 1)"
                    "(declare-const |scoped| Bool) (assert (not scoped))");
    assert(session.execute("(check-sat)").back().text == "sat");
    session.execute("(reset-assertions) (declare-const |let| Bool) (assert |let|)");
    assert(session.execute("(check-sat) (get-model)").back().text.find("(define-fun |let| () Bool true)")
           != std::string::npos);
}

void normalization_bounds_and_templates() {
    Session session;
    session.execute("\n\n(define-fun dup ((b Bool)) Bool (and b b)) (check-sat)");
    std::string term = "true";
    for (int i = 0; i != 18; ++i) term = "(dup " + term + ")";
    const auto error = rejects(session, "(assert " + term + ")");
    assert(error.category() == ErrorCategory::resource_limit);
    assert(error.span().begin.line == 1 && error.span().begin.offset >= 8);
    assert(session.last_result().status == CheckResult::sat);

    Limits larger;
    larger.max_depth = 600;
    const std::string nested = "(assert " + std::string(513, '(') + "true" + std::string(513, ')') + ")";
    try {
        session.execute(nested, larger);
        throw std::runtime_error("typed syntax depth limit not enforced");
    } catch (const Error& e) {
        assert(e.category() == ErrorCategory::resource_limit);
    }

    BoolEnvironment env{{"b", {}}, {"f", {{}, one("b")}}};
    assert(print(normalize_bool(one("(let ((b false)) f)"), env)) == "b");
    for (auto bad : {"absent", "f", "(unknown b)", "(not b b)", "(true b)", "99"}) {
        env.at("f").body = one(bad);
        try {
            normalize_bool(one("f"), env);
            throw std::runtime_error("malformed template normalized");
        } catch (const Error& e) {
            assert(e.span().begin.offset == 0 && e.span().end.offset == 1);
        }
    }
    try {
        normalize_bool(one("(not true)"), {}, {}, BoolNormalizationLimits{1, 512, 1000});
        throw std::runtime_error("template normalization limit not enforced");
    } catch (const UnsupportedBool& e) {
        assert(e.category() == ErrorCategory::resource_limit);
    }
}
void logic_selection_and_restrictions() {
    assert(find_logic("QF_UF") && find_logic("QF_BV") && find_logic("ALL"));
    assert(!find_logic("QF_LIA") && !find_logic("qf_bv"));
    assert(find_logic("QF_BV")->bitvector_functions);
    assert(!find_logic("QF_UF")->bitvector_sort);
    assert(!find_logic("ALL")->quantifiers);

    Session compatible;
    assert(!compatible.selected_logic() && compatible.logic_mode() == LogicMode::compatibility);
    assert(compatible.execute("(declare-const p Bool)(assert p)(check-sat)").back().text == "sat");
    assert(!compatible.selected_logic());

    Session strict(LogicMode::require_explicit);
    strict.execute("(set-option :produce-models true)(set-info :status sat)(echo \"ready\")");
    assert(rejects(strict, "(declare-const p Bool)").category() == ErrorCategory::semantic);
    assert(rejects(strict, "(check-sat)").category() == ErrorCategory::semantic);
    assert(rejects(strict, "(push 0)").category() == ErrorCategory::semantic);
    assert(rejects(strict, "(set-logic QF_NRA)").category() == ErrorCategory::unsupported);
    assert(!strict.selected_logic());
    strict.execute("(set-logic |QF_UF|)(declare-const p Bool)(assert p)(check-sat)");
    assert(strict.selected_logic() == find_logic("QF_UF"));
    for (auto bad : {"(declare-const x (_ BitVec 1))", "(declare-const x Int)",
                     "(declare-fun f (Bool) Bool)", "(assert (= #b0 #b0))",
                     "(assert (bvult #b0 #b1))", "(assert (forall ((x Bool)) x))"}) {
        rejects(strict, bad);
        assert(strict.execute("(get-value (p))").back().text == "((p true))");
    }
    strict.execute("(reset-assertions)");
    assert(strict.selected_logic() == find_logic("QF_UF"));
    strict.execute("(reset)");
    assert(!strict.selected_logic() && strict.logic_mode() == LogicMode::require_explicit);
    assert(rejects(strict, "(check-sat)").category() == ErrorCategory::semantic);
    strict.execute("(set-option :produce-models true)(set-logic QF_BV)(declare-const x (_ BitVec 1))"
                   "(assert (= (bvnot x) #b1))(check-sat)");
    assert(strict.execute("(get-value (x))").back().text == "((x #b0))");
    assert(rejects(strict, "(declare-const y (_ BitVec 0))").category() == ErrorCategory::semantic);
    assert(rejects(strict, "(declare-const y (_ BitVec 4097))").category() == ErrorCategory::unsupported);
    strict.execute("(define-fun f () Bool true)(check-sat)");
    assert(strict.execute("(get-value (f))").back().text == "((f true))");
    assert(rejects(strict, "(assert (= x #b00))").category() != ErrorCategory::syntax);
    assert(strict.execute("(get-value (x))").back().text == "((x #b0))");
    strict.execute("(reset)(set-logic ALL)");
    assert(strict.selected_logic() == find_logic("ALL"));
    strict.execute("(declare-const x (_ BitVec 1))(assert (= x #b1))");
    assert(strict.execute("(check-sat)").back().text == "sat");
}
} // namespace

void output_channel_options() {
    Session session;
    for (const auto& pair : {std::pair<const char*, const char*>{":regular-output-channel", "\"stdout\""},
                             {":diagnostic-output-channel", "\"stderr\""}}) {
        const std::string key = pair.first, value = pair.second;
        const auto read = [&] { return session.execute("(get-option " + key + ")").back(); };
        assert(read().text == value && std::get<OptionResponse>(read().payload).text == value);
        assert(session.execute("(set-option " + key + " " + value + ")").empty());
        for (const char* invalid : {"true", "0", "()", "|stdout|"}) {
            assert(rejects(session, "(set-option " + key + " " + invalid + ")").category()
                   == ErrorCategory::syntax);
            assert(read().text == value);
        }
        for (const char* unsupported : {"\"\"", "\"file.smt2\"", "\"stdout\"\"x\"",
                                        key == ":regular-output-channel" ? "\"stderr\"" : "\"stdout\""}) {
            assert(rejects(session, "(set-option " + key + " " + unsupported + ")").category()
                   == ErrorCategory::unsupported);
            assert(read().text == value);
        }
    }
    session.execute("(set-option :produce-models true)(declare-const p Bool)(assert p)(check-sat)");
    assert(rejects(session, "(set-option :regular-output-channel \"out\")").category()
           == ErrorCategory::unsupported);
    assert(session.execute("(get-value (p))").back().text == "((p true))");
    session.execute("(set-option :regular-output-channel \"stdout\")"
                    "(set-option :diagnostic-output-channel \"stderr\")(reset-assertions)");
    assert(session.execute("(get-option :regular-output-channel)").back().text == "\"stdout\"");
    session.execute("(reset)");
    assert(session.execute("(get-option :diagnostic-output-channel)").back().text == "\"stderr\"");
}

void protocol_phase_and_response_audit() {
    Session session;
    const auto level = [&] {
        return session.execute("(get-info :assertion-stack-levels)").back().text;
    };
    assert(level() == "(:assertion-stack-levels 0)");
    session.execute("(push 2)");
    assert(level() == "(:assertion-stack-levels 2)");
    session.execute("(pop 1)");
    assert(level() == "(:assertion-stack-levels 1)");
    const auto beyond = rejects(session, "(pop 2)");
    assert(beyond.category() == ErrorCategory::semantic
           && std::string(beyond.what()).find("assertion stack level") != std::string::npos);
    assert(level() == "(:assertion-stack-levels 1)");

    // Enabling :print-success answers the set-option command itself; a command
    // with its own response does not get an additional success line.
    auto replies = session.execute("(set-option :print-success true)(get-info :name)");
    assert(replies.size() == 2 && replies[0].text == "success"
           && replies[1].text == "(:name \"SMTLIB2\")");
    assert(session.execute("(set-option :print-success false)").empty());
    session.execute("(set-option :print-success true)");
    replies = session.execute("(reset)(get-option :print-success)");
    assert(replies.size() == 2 && replies[0].text == "success"
           && replies[1].text == "false");

    session.execute("(set-option :produce-models true)(set-logic QF_UF)");
    const auto second = rejects(session, "(set-logic QF_UF)");
    assert(second.category() == ErrorCategory::semantic
           && std::string(second.what()) == "logic has already been set");
    // Standard start-mode options must be set before set-logic, not merely
    // before the first check command.
    const auto after_logic = rejects(session, "(set-option :produce-models false)");
    assert(after_logic.category() == ErrorCategory::semantic
           && std::string(after_logic.what()).find("start mode") != std::string::npos);
    session.execute("(declare-const p Bool)(assert p)");
    assert(session.execute("(get-option :produce-models)").back().text == "true");
    session.execute("(check-sat)");
    const auto late = rejects(session, "(set-option :produce-models false)");
    assert(late.category() == ErrorCategory::semantic
           && std::string(late.what()).find("start mode") != std::string::npos);
    const auto global = rejects(session, "(set-option :global-declarations true)");
    assert(global.category() == ErrorCategory::semantic
           && std::string(global.what()).find("global-declarations") != std::string::npos);
    session.execute("(set-option :verbosity 3)");
    assert(session.execute("(get-option :verbosity)").back().text == "3");
    assert(rejects(session, "(set-option :random-seed 8)").category() == ErrorCategory::semantic);

    session.execute("(reset)");
    assert(!session.selected_logic());
    assert(session.execute("(get-option :produce-models)").back().text == "false");
    assert(session.execute("(get-option :verbosity)").back().text == "0");
    assert(level() == "(:assertion-stack-levels 0)");
    session.execute("(set-logic QF_BV)");
    assert(session.selected_logic() != nullptr);
    session.execute("(exit)");
    assert(rejects(session, "(check-sat)").category() == ErrorCategory::semantic);
}

void bv_definitions_response_and_named_audit() {
    Session s;
    const auto replies = s.execute(
        "(set-option :produce-models true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 2))"
        "(define-fun zero ((a (_ BitVec 2))) Bool (= a #b00))"
        "(define-fun pick ((b Bool) (a (_ BitVec 2)) (c (_ BitVec 2))) (_ BitVec 2) (ite b a c))"
        "(define-fun shadow ((a (_ BitVec 2))) (_ BitVec 2)"
        "  (let ((zero #b01)) (bvadd a zero)))"
        "(assert (zero (pick true x #b01)))"
        "(check-sat)(get-value (x (zero x) (pick false x #b01) (shadow #b01)))"
        "(get-model)");
    assert(replies.size() == 3 && replies[0].text == "sat");
    assert(replies[1].text
           == "((x #b00) ((zero x) true) ((pick false x #b01) #b01) ((shadow #b01) #b10))");
    assert(std::get<BVValuesResponse>(replies[1].payload).bindings.size() == 4);
    assert(replies[2].kind == ResponseKind::model && replies[2].text.front() == '('
           && replies[2].text.back() == ')'
           && replies[2].text.find("(define-fun x () (_ BitVec 2) #b00)") != std::string::npos);
    assert(s.execute("(get-value (x))").back().text == "((x #b00))");
    assert(rejects(s, "(get-value ())").category() == ErrorCategory::syntax);

    // get-assignment is independent of :produce-models; its response is a
    // parenthesized sequence of (name Boolean) pairs.
    Session assignment;
    assignment.execute("(set-option :produce-assignments true)(set-logic QF_BV)"
                       "(declare-const p Bool)(assert (! p :named a))(check-sat)");
    assert(assignment.execute("(get-assignment)").back().text == "((a true))");
    assert(!std::get<OptionResponse>(assignment.execute("(get-option :produce-models)")
                                        .back().payload).value);

    // A named term must be closed and well-sorted, but may have a BV sort.
    // Names are fresh and scoped; only assertions expand them. Arbitrary
    // Boolean assumptions remain accepted.
    Session named;
    named.execute("(set-option :produce-models true)(set-option :produce-assignments true)"
                  "(set-logic QF_BV)(declare-const x (_ BitVec 2))");
    named.execute("(assert (= (! x :named bad) #b00))(check-sat)");
    assert(named.execute("(get-assignment)").back().text == "()");
    const auto open = rejects(named, "(assert (let ((y #b00)) (! (= x y) :named open)))");
    assert(open.category() == ErrorCategory::semantic
           && std::string(open.what()).find("closed") != std::string::npos);
    named.execute("(assert (! (let ((z #b00)) (= x z)) :named inner))"
                  "(assert (! (= x #b00) :named a))");
    assert(rejects(named, "(assert (! (= x #b01) :named a))").category()
           == ErrorCategory::semantic);
    named.execute("(check-sat)");
    assert(named.execute("(get-value ((! (= x #b00) :named from_value)))").back().text
           == "(((! (= x #b00) :named from_value) true))");
    assert(named.execute("(check-sat-assuming ((! true :named from_check)))").back().text == "sat");
    assert(named.execute("(get-value (from_value from_check))").back().text
           == "((from_value true) (from_check true))");
    assert(named.execute("(get-assignment)").back().text.find("(from_check true)") != std::string::npos);
    assert(named.execute("(check-sat-assuming ((or true false)))").back().text == "sat");
    named.execute("(define-fun g () Bool (! true :named q))(assert q)");
    assert(rejects(named, "(define-fun-rec r ((a Bool)) Bool (r a))").category()
           == ErrorCategory::unsupported);
    Session history;
    history.execute("(push 1)(assert (! true :named n))(pop 1)");
    history.execute("(assert (! false :named n))");
    assert(rejects(history, "(assert (! true :named n))").category() == ErrorCategory::semantic);

    // Scoped definitions disappear on pop; :global-declarations retains them.
    Session scoped;
    scoped.execute("(set-logic QF_BV)(declare-const x (_ BitVec 2))(push 1)"
                   "(define-fun f ((a (_ BitVec 2))) Bool (= a x))(pop 1)");
    assert(rejects(scoped, "(assert (f x))").category() >= ErrorCategory::semantic);
    Session global;
    global.execute("(set-option :global-declarations true)(set-logic QF_BV)(push 1)"
                   "(define-fun f ((a (_ BitVec 2))) Bool (= a #b00))(pop 1)"
                   "(assert (f #b00))(check-sat)");
    assert(global.last_bv_result() && global.last_bv_result()->status == CheckResult::sat);

    // Parenthesized unsat-core names survive definition expansion.
    Session core;
    const auto core_replies = core.execute(
        "(set-option :produce-unsat-cores true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 2))"
        "(define-fun eq0 ((a (_ BitVec 2))) Bool (= a #b00))"
        "(assert (! (eq0 x) :named n))(assert (! (= x #b01) :named m))"
        "(check-sat)(get-unsat-core)");
    assert(core_replies[0].text == "unsat" && core_replies[1].text == "(n m)");
}

void named_annotations_and_info_modes() {
    // :named labels follow declaration scope: pop makes local labels reusable.
    Session reuse;
    reuse.execute("(set-option :produce-unsat-cores true)(declare-const p Bool)"
                  "(push 1)(assert (! p :named n))(pop 1)"
                  "(assert (! (not p) :named n))(check-sat)");
    Session reset_reuse;
    reset_reuse.execute("(declare-const p Bool)(assert (! p :named n))(reset-assertions)");
    assert(rejects(reset_reuse, "(assert (! (not p) :named n))").category() == ErrorCategory::semantic);
    assert(reset_reuse.execute("(assert n)(check-sat)").back().text == "sat");
    // First-level declarations survive reset-assertions; assertions are removed.
    Session reset_keep;
    reset_keep.execute("(set-option :produce-models true)(declare-const p Bool)"
                       "(assert p)(check-sat)(reset-assertions)(check-sat)");
    assert(reset_keep.execute("(get-value (p))").back().text.rfind("((p ", 0) == 0);
    Session clash;
    clash.execute("(declare-const p Bool)");
    assert(rejects(clash, "(assert (! p :named p))").category() == ErrorCategory::semantic);
    Session closed;
    closed.execute("(declare-const p Bool)");
    assert(rejects(closed, "(assert (let ((q p)) (! q :named n)))").category()
           == ErrorCategory::semantic);

    // The zero-attribute annotation is a documented extension.
    Session bare;
    assert(bare.execute("(assert (! true))(check-sat)").back().text == "sat");

    // The identity/empty-let extensions are Boolean-fragment only: the QF_BV
    // tape keeps the standard one-argument/one-binding grammar.
    Session bv_standard;
    bv_standard.execute("(set-logic QF_BV)");
    rejects(bv_standard, "(assert (and))");
    rejects(bv_standard, "(assert (distinct #b00))");
    rejects(bv_standard, "(assert (let () (= #b0 #b0)))");

    // A closed :named subterm may have a non-Bool sort; get-assignment reports
    // only the Boolean labels.
    Session bv;
    bv.execute("(set-option :produce-assignments true)(set-logic QF_BV)"
               "(declare-const x (_ BitVec 2))"
               "(assert (! (= (! (bvadd x #b00) :named sum) #b00) :named eqzero))"
               "(check-sat)");
    const auto assignment = bv.execute("(get-assignment)").back().text;
    assert(assignment.find("eqzero") != std::string::npos
           && assignment.find("sum") == std::string::npos);

    // Term queries can create inline definitions without discarding the
    // current model. A failed query must not publish the staged definitions.
    Session outside;
    outside.execute("(set-option :produce-models true)(declare-const p Bool)"
                    "(assert p)(check-sat)");
    assert(rejects(outside, "(get-value ((! p :named n) missing))").category()
           == ErrorCategory::semantic);
    assert(rejects(outside, "(get-value (n))").category() == ErrorCategory::semantic);
    assert(outside.execute("(get-value ((! p :named n) n))").back().text
           == "(((! p :named n) true) (n true))");
    assert(rejects(outside, "(set-option :reproducible-resource-limit 10)").category()
           == ErrorCategory::unsupported);
    assert(outside.execute("(get-option :reproducible-resource-limit)").back().text == "0");
}

void standard_session_semantics() {
    Session session(SyntaxMode::smtlib26);
    assert(rejects(session, "(assert true)").category() == ErrorCategory::semantic);
    const std::string numeral = "100000000000000000000000000000000000000000000";
    session.execute("(set-option :random-seed " + numeral + ")");
    assert(session.execute("(get-option :random-seed)").back().text == numeral);
    session.execute("(set-option :produce-proofs true)(set-option :produce-unsat-cores true)"
                    "(set-option :produce-unsat-assumptions true)(set-logic QF_UF)"
                    "(declare-const p Bool)(declare-const |@ has space| Bool)(set-info :note)");
    assert(rejects(session, "(push)").category() == ErrorCategory::syntax);
    assert(rejects(session, "(assert (let () true))").category() == ErrorCategory::syntax);
    assert(rejects(session, "(assert (and p))").category() == ErrorCategory::semantic);
    assert(rejects(session, "(declare-const |@p| Bool)").category() == ErrorCategory::semantic);
    assert(rejects(session, "(assert (let ((.local true)) .local))").category() == ErrorCategory::semantic);
    assert(rejects(session, "(check-sat-assuming ((or p p)))").category() == ErrorCategory::syntax);
    assert(rejects(session, "(check-sat-assuming (true))").category() == ErrorCategory::semantic);
    session.execute("(assert (! p :named n))");
    assert(session.execute("(check-sat-assuming ((not n)))").back().text == "unsat");
    assert(rejects(session, "(get-proof)").category() == ErrorCategory::semantic);
    assert(rejects(session, "(get-unsat-core)").category() == ErrorCategory::semantic);
    assert(session.execute("(get-unsat-assumptions)").back().text == "((not n))");
    session.execute("(assert (not p))(check-sat)");
    assert(session.execute("(get-unsat-core)").back().text == "(n)");
    assert(session.execute("(get-unsat-assumptions)").back().text == "()");
    assert(session.execute("(get-proof)").back().kind == ResponseKind::proof);

    Session recursive;
    recursive.execute("(set-option :produce-models true)"
                      "(define-fun-rec impossible ((p Bool)) Bool (not (impossible p)))");
    // Its defining equation has no Boolean interpretation, even though no
    // assertion calls the function. A bounded check must not report sat.
    assert(recursive.execute("(check-sat)").back().text == "unknown");
    assert(rejects(recursive, "(get-model)").category() == ErrorCategory::unsupported);
}

void inline_definitions_commit_in_postorder() {
    Session session;
    session.execute("(set-option :global-declarations true)(set-option :produce-assignments true)"
                    "(declare-const p Bool)(check-sat)");
    assert(rejects(session, "(assert (and later (! p :named later)))").category() == ErrorCategory::semantic);
    assert(rejects(session, "(assert (and (! p :named first) missing))").category() == ErrorCategory::semantic);
    assert(session.last_result().status == CheckResult::sat);
    assert(rejects(session, "(assert first)").category() == ErrorCategory::semantic);
    session.execute("(push 1)(assert (! (and (! p :named first) first) :named later))(pop 1)"
                    "(reset-assertions)(assert (not p))(check-sat)");
    assert(session.execute("(get-assignment)").back().text == "((later false) (first false))");
    session.execute("(assert later)");
    assert(session.execute("(check-sat)").back().text == "unsat");
    assert(rejects(session, "(declare-const first Bool)").category() == ErrorCategory::semantic);

    Session bitvectors;
    bitvectors.execute("(set-option :produce-models true)(set-logic QF_BV)"
                       "(declare-const x (_ BitVec 2))"
                       "(define-fun global-x () (_ BitVec 2) x)"
                       "(define-fun use-x ((x (_ BitVec 2))) (_ BitVec 2) global-x)"
                       "(assert (= x #b10))(assert (= (! (use-x #b00) :named saved) #b10))"
                       "(check-sat)");
    assert(bitvectors.execute("(get-value ((let ((x #b11)) global-x) saved))").back().text
           == "(((let ((x #b11)) global-x) #b10) (saved #b10))");
    assert(rejects(bitvectors, "(get-value ((use-x #b0)))").category() == ErrorCategory::semantic);
}

void typed_unknown_diagnostics() {
    Session limited(0);
    limited.execute("(declare-const p Bool)(check-sat)");
    const auto& boolean = limited.last_unknown_diagnostic().value();
    assert(boolean.category == UnknownCategory::resource_limit);
    assert(boolean.budget == UnknownBudget::boolean_variables && boolean.limit == 0);

    Session bv(1);
    const auto replies = bv.execute("(set-logic QF_BV)(declare-const x (_ BitVec 2))"
                                    "(push 1)(assert (= x #b10))(check-sat)(get-info :reason-unknown)");
    assert(std::get<CheckResult>(replies[0].payload) == CheckResult::unknown);
    const auto bv_reason = bv.last_unknown_diagnostic().value();
    assert(bv_reason.category == UnknownCategory::resource_limit);
    assert(bv_reason.budget == UnknownBudget::referenced_bits && bv_reason.limit == 1);
    assert(bv_reason.backend_reason == "BV search bit limit");
    assert(bv_reason.wire_reason == std::get<InfoResponse>(replies[1].payload).value);
    assert(bv_reason.backend_reason == bv.last_bv_result()->reason);
    assert(rejects(bv, "(assert (= x #b0))").category() == ErrorCategory::semantic);
    assert(bv.last_unknown_diagnostic()->backend_reason == bv_reason.backend_reason);
    assert(bv.execute("(check-sat)(get-info :reason-unknown)").back().text == replies[1].text);
    bv.execute("(pop 1)");
    assert(!bv.last_unknown_diagnostic());
    assert(rejects(bv, "(get-info :reason-unknown)").category() == ErrorCategory::semantic);
    assert(bv.execute("(check-sat)").back().text == "sat");
    assert(!bv.last_unknown_diagnostic());

    assert(bv.execute("(check-sat-assuming ((= x #b00)))").back().text == "unknown");
    assert(bv.last_unknown_diagnostic());
    assert(rejects(bv, "(check-sat extra)").category() == ErrorCategory::syntax);
    assert(bv.last_unknown_diagnostic());
    assert(bv.execute("(check-sat-assuming ())").back().text == "sat");
    assert(!bv.last_unknown_diagnostic());

    SatLimits gates;
    gates.max_bv_gates = 0;
    Session gated_bv(64, gates);
    gated_bv.execute("(set-logic QF_BV)(declare-const x (_ BitVec 17))"
                     "(assert (= x (_ bv0 17)))(check-sat)");
    assert(gated_bv.last_unknown_diagnostic()->category == UnknownCategory::resource_limit);
    assert(gated_bv.last_unknown_diagnostic()->budget == UnknownBudget::bv_gates);
    assert(gated_bv.last_unknown_diagnostic()->limit == 0);

    Session lia;
    lia.execute("(set-logic QF_LIA)(declare-const x Int)"
                "(assert (not (and (= x 1) (= x 2))))(check-sat)");
    assert(lia.last_unknown_diagnostic()->category == UnknownCategory::unsupported);
    assert(lia.last_unknown_diagnostic()->budget == UnknownBudget::none);
    assert(lia.execute("(get-info :reason-unknown)").back().text == "(:reason-unknown incomplete)");
    lia.execute("(reset)");
    assert(!lia.last_unknown_diagnostic());
    lia.execute("(set-logic QF_LIA)(declare-const x Int)(assert (distinct x 0))(check-sat)");
    assert(lia.last_unknown_diagnostic()->category == UnknownCategory::incomplete);

    SatLimits limits;
    limits.max_work = 0;
    Session bounded(64, limits);
    bounded.execute("(set-logic QF_LIA)(assert true)(check-sat)");
    assert(bounded.last_unknown_diagnostic()->category == UnknownCategory::resource_limit);
    assert(bounded.last_unknown_diagnostic()->budget == UnknownBudget::lia_work);
    assert(bounded.last_unknown_diagnostic()->limit == 0);
    bounded.execute("(reset-assertions)");
    assert(!bounded.last_unknown_diagnostic());

    Session proof_lia(SyntaxMode::smtlib26);
    proof_lia.execute("(set-option :produce-proofs true)(set-logic QF_LIA)(declare-const x Int)"
                      "(assert (> x 0))(assert (< x 0))(check-sat)");
    assert(proof_lia.last_unknown_diagnostic()->category == UnknownCategory::unsupported);
    assert(proof_lia.last_unknown_diagnostic()->budget == UnknownBudget::none);

    limits.max_work = 8; // sufficient for the unit conflict, not its refutation tree
    Session proof_limit(64, limits, LogicMode::require_explicit, SyntaxMode::smtlib26);
    const std::string contradiction = "(set-logic QF_UF)(assert false)(check-sat)";
    assert(proof_limit.execute(contradiction).back().text == "unsat");
    const auto unproved = proof_limit.execute("(reset)(set-option :produce-proofs true)" + contradiction);
    assert(unproved.back().text == "unknown");
    assert(proof_limit.last_unknown_diagnostic()->category == UnknownCategory::resource_limit);
    assert(proof_limit.last_unknown_diagnostic()->budget == UnknownBudget::proof_work);
    assert(rejects(proof_limit, "(get-proof)").category() == ErrorCategory::semantic);
}

void checked_arithmetic_models() {
    const std::string script =
        "(set-option :produce-models true)(set-logic QF_BV)"
        "(declare-const negative Bool)(declare-const x (_ BitVec 64))(declare-const y (_ BitVec 64))"
        "(define-fun t0 () (_ BitVec 65) (bvadd ((_ sign_extend 1) x) (_ bv1 65)))"
        "(define-fun t1 () (_ BitVec 128) (bvmul ((_ sign_extend 64) x) (_ bv3 128)))"
        "(assert (= x (_ bv18446744073709551614 64)))(assert (= y (_ bv3 64)))"
        "(assert (= negative (bvslt x y)))(assert (ite negative (bvsgt y x) false))"
        "(assert (= ((_ extract 63 0) t0) (_ bv18446744073709551615 64)))"
        "(assert (= ((_ extract 63 0) t1) (_ bv18446744073709551610 64)))(check-sat)";
    std::string first_model;
    for (int run = 0; run < 2; ++run) {
        Session bv(129);
        assert(bv.execute(script).back().text == "sat");
        const auto narrow = bv.execute("(get-value (negative x y))").back();
        const auto& values = std::get<BVValuesResponse>(narrow.payload).bindings;
        assert(values.size() == 3 && values[0].first.atom == "negative");
        assert(values[0].second.width == 0 && values[0].second.value == 1);
        assert(values[1].first.atom == "x" && values[1].second.width == 64 &&
               values[1].second.value == UINT64_C(18446744073709551614));
        assert(values[2].first.atom == "y" && values[2].second.width == 64 && values[2].second.value == 3);
        const auto wide = bv.execute("(get-value (t0 t1))").back();
        const auto& intermediates = std::get<WideBVValuesResponse>(wide.payload).bindings;
        assert(intermediates[0].second.width == 65 && intermediates[0].second.value == (Integer(1) << 65) - 1);
        assert(intermediates[1].second.width == 128 && intermediates[1].second.value == (Integer(1) << 128) - 6);
        if (run == 0) first_model = narrow.text + wide.text;
        else assert(first_model == narrow.text + wide.text);
    }
}

void proof_replays_conflicting_component() {
    // ALL partitions this conjunction. The BV conflict proves UNSAT even
    // though the arithmetic disjunction has no supported LIA translation.
    const std::string script =
        "(set-option :produce-proofs true)(set-logic ALL)"
        "(declare-const x (_ BitVec 17))(declare-const unused (_ BitVec 300))"
        "(declare-const i Int)(assert (and (or (= i 0) (= i 1))"
        "(bvslt x (_ bv0 17)) (bvsge x (_ bv0 17))))(check-sat)(get-proof)";
    std::string first_proof;
    for (int run = 0; run < 2; ++run) {
        Session session(SyntaxMode::smtlib26);
        const auto replies = session.execute(script);
        assert(replies.front().text == "unsat");
        const auto& proof = std::get<ProofResponse>(replies.back().payload);
        assert(proof.independently_checked && proof.cnf && check_unsat_certificate(*proof.cnf));
        const auto wire = parse_proof(replies.back().text);
        assert(wire.variables == proof.cnf->variables && wire.clauses == proof.cnf->clauses);
        assert(wire.certificate.preorder == proof.cnf->certificate.preorder);
        // Replay the actual conflicting inputs in their search order (the
        // stack visits the conjunction from right to left).
        const auto replay = bv_solver::check_certified({{"x", 17}},
            parse("(bvsge x (_ bv0 17)) (bvslt x (_ bv0 17))"), BoolSolver::default_max_variables);
        assert(replay.variables == wire.variables && replay.clauses == wire.clauses);
        assert(!check_unsat_certificate(wire.variables, {}, wire.certificate));
        if (run == 0) first_proof = replies.back().text;
        else assert(first_proof == replies.back().text);
    }
}

int main() {
    typed_unknown_diagnostics();
    checked_arithmetic_models();
    proof_replays_conflicting_component();
    protocol_phase_and_response_audit();
    bv_definitions_response_and_named_audit();
    finite_lia();
    scalar_query_payloads();
    deep_lia_assertions();
    strict_lia_product_grammar();
    recursive_definitions_and_sorts();
    output_channel_options();
    standalone_error_behavior();
    logic_selection_and_restrictions();
    command_state_and_diagnostics();
    assumptions_and_resets();
    model_production_default_and_boundaries();
    options_that_gate_queries_are_independent();
    repeated_commands_and_exit();
    check_assumptions_do_not_survive_a_new_result();
    unsupported_queries_preserve_results();
    conformance_queries();
    closed_conformance_holes();
    model_definitions_are_complete_and_capture_free();
    scoped_boolean_terms();
    normalization_bounds_and_templates();
    named_annotations_and_info_modes();
    standard_session_semantics();
    inline_definitions_commit_in_postorder();
}
