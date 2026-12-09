#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/bitvector.hpp>
#include <smtlib2/bv_solver.hpp>
#include <smtlib2/session.hpp>
#include <cassert>
#include <string>
#include <vector>

using namespace smtlib2;

namespace {
void exhaustive_small_values() {
    bv_solver::Environment env{{"x", 3}, {"y", 3}, {"unused", 64}};
    for (const std::string op : {"bvadd", "bvsub", "bvmul", "bvand", "bvor", "bvxor", "bvult"}) {
        const auto term = parse("(" + op + " x y)").at(0);
        const auto square = parse("(= (" + op + " x x) y)");
        if (op != "bvult") {
            auto answer = bv_solver::check(env, square);
            assert(answer.status == CheckResult::sat && answer.model.size() == 3);
            assert(bv_solver::value(square[0], env, answer.model));
        }
        for (unsigned x = 0; x < 8; ++x) for (unsigned y = 0; y < 8; ++y) {
            const unsigned expected = op == "bvadd" ? x+y : op == "bvsub" ? x+8-y :
                op == "bvmul" ? x*y : op == "bvand" ? x&y : op == "bvor" ? x|y :
                op == "bvxor" ? x^y : x<y;
            assert(bv_solver::value(term, env, {{"x", x}, {"y", y}}) == (expected & 7));
        }
    }
    assert(bv_solver::check(env, parse("(= (bvmul x x) #b011)")).status == CheckResult::unsat);
    auto limited = bv_solver::check(env, parse("(= x y)"), 5);
    assert(limited.status == CheckResult::unknown && limited.model.empty());
    assert(bv_solver::check({}, parse("(= #b0 #b0)"), 16, 6).status == CheckResult::unknown);
    auto overflow = parse("(= (bvadd #xffffffffffffffff #x0000000000000001) #x0000000000000000)");
    assert(bv_solver::check({}, overflow).status == CheckResult::sat);
}

void search_and_budget() {
    const bv_solver::Environment env{{"x", 3}, {"y", 3}, {"unused", 64}};
    for (unsigned k = 0; k < 8; ++k) {
        const auto assertions = parse("(= (bvadd x y) #b000) (bvult y x) (= (bvmul x y) " +
                                      bv_solver::literal(3, k) + ")");
        const auto holds = [k](std::uint64_t x, std::uint64_t y) {
            return (x + y) % 8 == 0 && y < x && x * y % 8 == k;
        };
        bool found = false;
        for (unsigned x = 0; x < 8; ++x) for (unsigned y = 0; y < 8; ++y)
            found |= holds(x, y);
        const auto result = bv_solver::check(env, assertions);
        assert(result.status == (found ? CheckResult::sat : CheckResult::unsat));
        if (found) {
            assert(result.model.size() == 3 && result.model.at("unused") == 0);
            assert(holds(result.model.at("x"), result.model.at("y")));
            assert(result.model == bv_solver::check(env, assertions).model);
        } else assert(result.model.empty());
    }

    const bv_solver::Environment flag{{"flag", 0}};
    auto exact = [&](std::string_view assertion, std::size_t first, CheckResult status) {
        const auto terms = parse(assertion);
        for (std::size_t budget = 0; budget < first; ++budget) {
            const auto result = bv_solver::check(flag, terms, 16, budget);
            assert(result.status == CheckResult::unknown && result.model.empty());
            assert(result.reason == "BV work limit");
        }
        assert(bv_solver::check(flag, terms, 16, first).status == status);
    };
    exact("flag", 7, CheckResult::sat); // two assignments, plus final witness check
    exact("(distinct flag flag)", 12, CheckResult::unsat);

    const auto last = bv_solver::check({{"x", 16}}, parse("(= x #xffff)"));
    assert(last.status == CheckResult::sat && last.model.at("x") == 65535);
    assert(bv_solver::check({{"x", 17}}, parse("(= x x)"), 100).status == CheckResult::sat);
}

void width_and_input_limits() {
    for (const auto* t : {
        "(= (bvneg #b1) #b1)",
        "(= (bvnot #b0) #b1)",
        "(= (bvmul #xffffffffffffffff #xffffffffffffffff) #x0000000000000001)",
        "(= (bvsub #x0000000000000000 #x0000000000000001) #xffffffffffffffff)",
        "(bvult #x7fffffffffffffff #x8000000000000000)"
    }) assert(bv_solver::check({}, parse(t)).status == CheckResult::sat);
    assert(bv_solver::literal(64, UINT64_MAX) == "#b" + std::string(64, '1'));
    assert(bv_solver::value(parse(bv_solver::literal(64, UINT64_MAX)).front(), {}, {}) == UINT64_MAX);

    const bv_solver::Environment env{{"flag", 0}, {"x", 1}};
    const auto both = parse("(=> (bvult #b0 x) flag)").front();
    for (const auto& invalid : {bv_solver::Model{{"flag", 0}, {"x", 2}},
                                bv_solver::Model{{"flag", 2}, {"x", 0}}}) {
        bool rejected = false;
        try { (void)bv_solver::value(both, env, invalid); }
        catch (const std::invalid_argument&) { rejected = true; }
        assert(rejected);
    }
    bool missing = false;
    try { (void)bv_solver::value(both, env, {{"x", 0}}); }
    catch (const std::out_of_range&) { missing = true; }
    assert(missing);

    auto reject = [](const SExpr& term) {
        bool rejected = false;
        try { (void)bv_solver::check({}, {parse("false").front(), term}); }
        catch (const Error&) { rejected = true; }
        assert(rejected);
    };
    reject(parse("(= #b0 #b00)").front());
    reject(parse("(= #b" + std::string(65, '1') + " #b0)").front());
    reject(parse("(or true (bvunsupported #b0))").front());
    auto forged_atom = parse("#b0").front();
    forged_atom.children.push_back(parse("missing").front());
    auto equality = parse("(= #b0 #b0)").front();
    equality.children[1] = std::move(forged_atom);
    reject(equality);
    equality = parse("(= #b0 #b0)").front();
    equality.atom = "ignored payload";
    reject(equality);

    auto at_cap = std::string("true");
    for (unsigned i = 0; i < 15; ++i) at_cap = "(and " + at_cap + " " + at_cap + ")";
    at_cap = "(not " + at_cap + ")"; // 65,536 instructions
    assert(bv_solver::check({}, parse(at_cap)).status == CheckResult::unsat);
    const auto too_many = bv_solver::check({}, parse("(not " + at_cap + ")"));
    assert(too_many.status == CheckResult::unknown && too_many.model.empty());
    assert(too_many.reason == "BV expression limit exceeded");

    std::string deep;
    for (unsigned i = 0; i < 256; ++i) deep += "(not ";
    deep += "true" + std::string(256, ')');
    assert(bv_solver::check({}, parse(deep)).status == CheckResult::sat);
    const auto too_deep = bv_solver::check({}, parse("(not " + deep + ")"));
    assert(too_deep.status == CheckResult::unknown && too_deep.model.empty());
    assert(too_deep.reason == "BV expression limit exceeded");
}

void source_witness_validation() {
    const bv_solver::Environment env{{"x", 2}, {"y", 2}};
    const bv_solver::Model model{{"x", 0}, {"y", 1}};
    const auto term = parse("(= (bvsub x y) y)").front();
    bv_solver::detail::Program tape;
    assert(bv_solver::detail::compile(term, env, tape) == 0);
    std::vector<std::uint64_t> stack;
    assert(bv_solver::detail::run(tape, model, stack) == 0); // (0 - 1) mod 4 >= 1
    // Replay of a faulty tape with reversed subtraction operands accepts
    // this false witness; evaluation of the source still rejects it.
    std::swap(tape[0], tape[1]);
    assert(bv_solver::detail::run(tape, model, stack) == 1);
    bv_solver::detail::TypedValue checked;
    sat_detail::WorkBudget work{tape.size()};
    assert(bv_solver::detail::evaluate_source(term, env, model, checked, work));
    assert(checked.width == 0 && checked.value == 0 && work.remaining == 0);
}

void core_shapes_and_fixed_size_values() {
    const bv_solver::Environment env{{"p", 0}, {"q", 0}, {"r", 0}, {"x", 4}};
    const bv_solver::Model model{{"p", 1}, {"q", 0}, {"r", 1}, {"x", 10}};
    struct Case { const char* text; bool value; };
    const Case cases[] = {
        // Core connectives keep their SMT-LIB arity, chaining and associativity.
        {"(and p q p)", false}, {"(or p q p)", true}, {"(xor p q p)", false},
        {"(xor p q r)", false}, {"(=> p q p)", true}, {"(=> p p q)", false},
        {"(=> q p r)", true}, {"(= p q p)", false}, {"(= p r p)", true},
        {"(distinct p q)", true}, {"(distinct p q p)", false}, {"(distinct p q r)", false},
        {"(ite p q r)", false}, {"(ite q p r)", true}, {"(not p)", false},
        // Decimal indexed literals and literal widths.
        {"(= (_ bv10 4) #b1010)", true}, {"(= (_ bv10 4) x)", true},
        {"(= (_ bv0 1) #b0)", true}, {"(= (_ bv15 4) #xf)", true},
        {"(= (_ bv21 4) #b0101)", true}, {"(= (_ bv8 3) #b000)", true},
        {"(= (bvcomp #b1010 #b1010) #b1)", true},
        {"(= (bvcomp #b1010 #b1011) #b0)", true},
        // Indexed operations.
        {"(= ((_ extract 1 0) x) #b10)", true},
        {"(= ((_ extract 3 3) x) #b1)", true},
        {"(= ((_ zero_extend 2) #b10) #b0010)", true},
        {"(= ((_ sign_extend 2) #b10) #b1110)", true},
        {"(= ((_ sign_extend 0) #b10) #b10)", true},
        {"(= ((_ repeat 3) #b10) #b101010)", true},
        {"(= ((_ rotate_left 1) #b1000) #b0001)", true},
        {"(= ((_ rotate_right 1) #b0001) #b1000)", true},
        {"(= ((_ rotate_left 4) #b1011) #b1011)", true},
        {"(= (concat #b1 #b010) #b1010)", true},
        {"(= (concat #b1 #b010) x)", true},
        // Shifts: an out-of-range distance is not a modulo distance.
        {"(= (bvshl x #b0001) #b0100)", true},
        {"(= (bvlshr x #b0010) #b0010)", true},
        {"(= (bvashr x #b0001) #b1101)", true},
        {"(= (bvshl x #b1111) #b0000)", true},
        {"(= (bvashr x #b1111) #b1111)", true},
        {"(= (bvashr #b0111 #b1111) #b0000)", true},
        {"(= (bvlshr x #b1111) #b0000)", true},
        // Division and remainder at a zero divisor follow FixedSizeBitVectors.
        {"(= (bvudiv x #b0000) #b1111)", true}, {"(= (bvurem x #b0000) x)", true},
        {"(= (bvsdiv #b1000 #b0000) #b0001)", true},
        {"(= (bvsdiv #b0111 #b0000) #b1111)", true},
        {"(= (bvsrem x #b0000) x)", true}, {"(= (bvsmod x #b0000) x)", true},
        {"(= (bvsdiv #b1000 #b1111) #b1000)", true},
        {"(= (bvsrem #b1000 #b1111) #b0000)", true},
        {"(= (bvsmod #b1001 #b0010) #b0001)", true},
        {"(= (bvsrem #b1001 #b0010) #b1111)", true},
        {"(= (bvudiv #b1001 #b0010) #b0100)", true},
        {"(= (bvurem #b1001 #b0010) #b0001)", true},
        // Comparisons distinguish the signed and unsigned orders.
        {"(bvslt #b1000 #b0111)", true}, {"(bvult #b1000 #b0111)", false},
        {"(bvsge x x)", true}, {"(bvuge x x)", true}, {"(bvsgt #b1000 #b0111)", false},
    };
    std::size_t satisfiable_cases = 0, falsifiable_cases = 0;
    for (const auto& entry : cases) {
        const auto term = parse(entry.text).front();
        assert((bv_solver::value(term, env, model) != 0) == entry.value);
        // Decide satisfiability and validity by evaluation, then require the
        // exhaustive search to reach the same two answers.
        bool any_true = false, any_false = false;
        for (unsigned p = 0; p != 2; ++p) for (unsigned q = 0; q != 2; ++q)
        for (unsigned r = 0; r != 2; ++r) for (unsigned x = 0; x != 16; ++x) {
            const bv_solver::Model row{{"p", p}, {"q", q}, {"r", r}, {"x", x}};
            (bv_solver::value(term, env, row) ? any_true : any_false) = true;
        }
        const auto positive = bv_solver::check(env, {term});
        assert(positive.status == (any_true ? CheckResult::sat : CheckResult::unsat));
        if (any_true) assert(bv_solver::value(term, env, positive.model) != 0);
        const auto negative = bv_solver::check(env, parse("(not " + std::string(entry.text) + ")"));
        assert(negative.status == (any_false ? CheckResult::sat : CheckResult::unsat));
        satisfiable_cases += any_true;
        falsifiable_cases += any_false;
    }
    assert(satisfiable_cases > 45 && falsifiable_cases > 20);
    // A Bool subterm of a bit-vector expression keeps its own sort.
    assert(bv_solver::width(parse("(ite (bvule x #b1010) x (bvnot x))").front(), env) == 4);
    assert(bv_solver::width(parse("(= x (concat #b1 #b010))").front(), env) == 0);
    assert(bv_solver::width(parse("((_ extract 0 0) x)").front(), env) == 1);
}

std::string indexed(std::uint64_t value, unsigned width) {
    return "(_ bv" + std::to_string(value) + " " + std::to_string(width) + ")";
}

// Cross-check the fragment's concrete operations against the exact-value class,
// which implements the same theory with arbitrary-precision integers.
void differential_against_bitvector() {
    const unsigned widths[] = {1, 2, 3, 4, 5, 8, 13, 16, 32, 64};
    const char* binary[] = {"bvand", "bvor", "bvxor", "bvadd", "bvsub", "bvmul",
                            "bvshl", "bvlshr", "bvashr", "bvudiv", "bvurem",
                            "bvsdiv", "bvsrem", "bvsmod"};
    const char* unary[] = {"bvnot", "bvneg"};
    std::size_t checks = 0;
    for (unsigned width : widths) {
        const auto top = width == 64 ? UINT64_MAX : (std::uint64_t{1} << width) - 1;
        std::vector<std::uint64_t> samples;
        if (width <= 5) {
            for (std::uint64_t v = 0; v <= top; ++v) samples.push_back(v);
        } else {
            samples = {0, 1, 2, 3, top, top - 1, top >> 1, (top >> 1) + 1};
        }
        const auto convert = [&](std::uint64_t v) { return BitVector(width, Integer(std::to_string(v))); };
        const auto expect = [&](const std::string& text, const BitVector& expected) {
            ++checks;
            assert(std::to_string(bv_solver::value(parse(text).front(), {}, {}))
                   == expected.unsigned_value().to_string());
        };
        for (auto a : samples) {
            const auto x = convert(a);
            const auto left = indexed(a, width);
            for (const auto* op : unary)
                expect("(" + std::string(op) + " " + left + ")",
                       std::string(op) == "bvnot" ? ~x : -x);
            for (unsigned low = 0; low < width; ++low)
                for (unsigned high = low; high < width; ++high)
                    expect("((_ extract " + std::to_string(high) + " " + std::to_string(low)
                               + ") " + left + ")", x.extract(high, low));
            for (unsigned k = 0; k + width <= 64 && k <= 4; ++k) {
                const auto extended = std::to_string(k);
                expect("((_ zero_extend " + extended + ") " + left + ")",
                       BitVector(width + k, x.unsigned_value()));
                expect("((_ sign_extend " + extended + ") " + left + ")",
                       BitVector(width + k, x.signed_value()));
            }
            for (unsigned k = 1; k * width <= 64 && k <= 3; ++k) {
                BitVector repeated = x;
                for (unsigned i = 1; i < k; ++i) repeated = repeated.concat(x);
                expect("((_ repeat " + std::to_string(k) + ") " + left + ")", repeated);
            }
            for (unsigned k = 0; k <= width + 1; ++k) {
                const unsigned shift = k % width;
                auto left_rotate = x, right_rotate = x;
                if (shift) {
                    left_rotate = BitVector(width, x.unsigned_value() << shift)
                                | BitVector(width, x.unsigned_value() >> (width - shift));
                    right_rotate = BitVector(width, x.unsigned_value() >> shift)
                                 | BitVector(width, x.unsigned_value() << (width - shift));
                }
                const auto count = std::to_string(k);
                expect("((_ rotate_left " + count + ") " + left + ")", left_rotate);
                expect("((_ rotate_right " + count + ") " + left + ")", right_rotate);
            }
            if (2 * width <= 64) expect("(concat " + left + " " + left + ")", x.concat(x));
            for (auto b : samples) {
                const auto y = convert(b);
                const auto right = indexed(b, width);
                const auto pair = [&](const char* op) {
                    return "(" + std::string(op) + " " + left + " " + right + ")";
                };
                for (const auto* op : binary) {
                    const std::string name(op);
                    const BitVector expected = name == "bvand" ? x & y : name == "bvor" ? x | y
                        : name == "bvxor" ? x ^ y : name == "bvadd" ? x + y : name == "bvsub" ? x - y
                        : name == "bvmul" ? x * y : name == "bvshl" ? x.shl(y)
                        : name == "bvlshr" ? x.lshr(y) : name == "bvashr" ? x.ashr(y)
                        : name == "bvudiv" ? x.udiv(y) : name == "bvurem" ? x.urem(y)
                        : name == "bvsdiv" ? x.sdiv(y) : name == "bvsrem" ? x.srem(y) : x.smod(y);
                    expect(pair(op), expected);
                }
                const int u = x.unsigned_compare(y), s = x.signed_compare(y);
                const struct { const char* op; bool value; } compares[] = {
                    {"bvult", u < 0}, {"bvule", u <= 0}, {"bvugt", u > 0}, {"bvuge", u >= 0},
                    {"bvslt", s < 0}, {"bvsle", s <= 0}, {"bvsgt", s > 0}, {"bvsge", s >= 0}};
                for (const auto& compare : compares)
                    assert((bv_solver::value(parse(pair(compare.op)).front(), {}, {}) != 0)
                           == compare.value);
            }
        }
    }
    assert(checks > 10000);
}

void symbolic_search_agrees_with_enumeration() {
    const bv_solver::Environment env{{"x", 3}, {"y", 3}};
    const char* formulas[] = {
        "(= (bvadd x y) #b000)", "(bvult (bvnot x) y)", "(= (bvsdiv x y) #b001)",
        "(bvslt x y)", "(= (bvsmod x y) #b111)", "(= (concat x y) #b101101)",
        "(= ((_ rotate_left 1) x) y)", "(ite (bvule x y) (= (bvmul x y) #b010) (bvugt x y))",
        "(= ((_ zero_extend 1) ((_ extract 1 0) x)) (bvor y #b000))",
        "(distinct x y (bvneg x))", "(and (bvsge x #b000) (bvsle x #b011) (= y (bvshl x #b001)))",
        "(= ((_ sign_extend 2) #b1) ((_ repeat 3) #b1))", "(= ((_ repeat 3) #b1) (bvneg y))",
        "(= (bvurem x #b000) #b001)", "(= (bvsrem x #b000) #b000)"
    };
    for (const auto* text : formulas) {
        const auto terms = parse(text);
        bool satisfiable = false;
        for (unsigned x = 0; x < 8 && !satisfiable; ++x)
            for (unsigned y = 0; y < 8 && !satisfiable; ++y)
                satisfiable = bv_solver::value(terms[0], env, {{"x", x}, {"y", y}}) != 0;
        const auto result = bv_solver::check(env, terms);
        assert(result.status == (satisfiable ? CheckResult::sat : CheckResult::unsat));
        if (satisfiable) {
            assert(bv_solver::value(terms[0], env, result.model) == 1);
            assert(result.model.size() == 2);
        } else assert(result.model.empty());
    }
    // A term that exceeds the search budget stays unknown, never unsat.
    const bv_solver::Environment wide{{"x", 16}, {"y", 16}};
    const auto bounded = bv_solver::check(wide, parse("(= (bvmul x y) x)"));
    assert(bounded.status == CheckResult::unknown && bounded.model.empty());
    assert(bounded.reason == "BV search bit limit");
}

// Deterministic random well-sorted terms. The exhaustive search must agree
// with the independent tree evaluator on satisfiability and on its witness.
class Formulas {
public:
    unsigned draw(unsigned n) {
        bits ^= bits << 13;
        bits ^= bits >> 17;
        bits ^= bits << 5;
        return bits % n;
    }

    // A term of sort (_ BitVec 3); every constructor preserves that width.
    std::string word(unsigned depth) {
        static const char* leaves[] = {"x", "y", "#b000", "#b001", "#b010", "#b111", "(_ bv5 3)"};
        static const char* binary[] = {"bvadd", "bvsub", "bvmul", "bvand", "bvor", "bvxor",
                                       "bvshl", "bvlshr", "bvashr", "bvudiv", "bvurem",
                                       "bvsdiv", "bvsrem", "bvsmod"};
        if (!depth || !draw(4)) return leaves[draw(7)];
        switch (draw(6)) {
        case 0: return "(" + std::string(binary[draw(14)]) + " " + word(depth - 1) + " " + word(depth - 1) + ")";
        case 1: return std::string(draw(2) ? "(bvnot " : "(bvneg ") + word(depth - 1) + ")";
        case 2: return "((_ rotate_left " + std::to_string(draw(4)) + ") " + word(depth - 1) + ")";
        case 3: return "((_ rotate_right " + std::to_string(draw(4)) + ") " + word(depth - 1) + ")";
        case 4: return "(ite " + boolean(depth - 1) + " " + word(depth - 1) + " " + word(depth - 1) + ")";
        default: return "((_ extract 2 0) " + word(depth - 1) + ")";
        }
    }

    std::string boolean(unsigned depth) {
        static const char* connectives[] = {"and", "or", "xor", "=>"};
        static const char* comparisons[] = {"bvult", "bvule", "bvugt", "bvuge",
                                            "bvslt", "bvsle", "bvsgt", "bvsge"};
        if (!depth || !draw(4)) return draw(2) ? "p" : "(= " + word(1) + " " + word(1) + ")";
        switch (draw(9)) {
        case 0: return "(not " + boolean(depth - 1) + ")";
        case 1: case 2: case 3: case 4:
            return "(" + std::string(connectives[draw(4)]) + " " + boolean(depth - 1) + " "
                 + boolean(depth - 1) + ")";
        case 5: return "(ite " + boolean(depth - 1) + " " + boolean(depth - 1) + " " + boolean(depth - 1) + ")";
        case 6: return "(= " + word(depth - 1) + " " + word(depth - 1) + ")";
        case 7: return "(distinct " + word(1) + " " + word(1) + ")";
        default: return "(" + std::string(comparisons[draw(8)]) + " " + word(depth - 1) + " "
                      + word(depth - 1) + ")";
        }
    }

private:
    std::uint32_t bits = 0x9e3779b9U;
};

void differential_search_over_random_terms() {
    const bv_solver::Environment env{{"x", 3}, {"y", 3}, {"p", 0}};
    Formulas formulas;
    unsigned wildcards = 0, determined = 0, sats = 0, unsats = 0;
    for (unsigned test = 0; test < 240; ++test) {
        // Conjoin several independent constraints so that contradictions, not
        // just satisfiable formulas, drive the search.
        std::string assertion = formulas.boolean(1 + formulas.draw(2));
        for (unsigned extra = formulas.draw(3); extra; --extra)
            assertion = "(and " + assertion + " " + formulas.boolean(1 + formulas.draw(2)) + ")";
        const auto terms = parse(assertion);
        bool satisfiable = false, falsifiable = false;
        for (unsigned x = 0; x != 8; ++x) for (unsigned y = 0; y != 8; ++y)
        for (unsigned p = 0; p != 2; ++p) {
            const bv_solver::Model row{{"x", x}, {"y", y}, {"p", p}};
            (bv_solver::value(terms[0], env, row) ? satisfiable : falsifiable) = true;
        }
        const auto result = bv_solver::check(env, terms);
        if (result.status == CheckResult::unknown) {
            ++wildcards;
            continue;
        }
        ++determined;
        satisfiable ? ++sats : ++unsats;
        assert(result.status == (satisfiable ? CheckResult::sat : CheckResult::unsat));
        if (satisfiable) {
            assert(result.model.size() == 3);
            assert(bv_solver::value(terms[0], env, result.model) == 1);
        } else assert(result.model.empty());
        assert(bv_solver::check(env, parse("(not " + assertion + ")")).status
               == (falsifiable ? CheckResult::sat : CheckResult::unsat));
    }
    assert(determined == 240 && wildcards == 0 && sats > 100 && unsats > 60);
}

void sort_and_index_errors() {
    const bv_solver::Environment env{{"x", 3}, {"y", 3}, {"p", 0}, {"wide", 40}};
    const auto rejects = [&](std::string_view text) {
        bool rejected = false;
        try { (void)bv_solver::width(parse(text).front(), env); }
        catch (const Error&) { rejected = true; }
        assert(rejected);
    };
    for (const auto* text : {
            // Widths and indices must fit the operand and the implementation.
            "((_ extract 3 0) x)", "((_ extract 0 1) x)", "((_ extract 2) x)",
            "((_ extract 1 0 0) x)", "((_ repeat 0) x)", "((_ repeat 32) x)",
            "((_ zero_extend 62) x)", "((_ sign_extend 62) x)", "(concat wide wide)",
            // Decimal literals wrap modulo 2^w, so (_ bv8 3) is legal.
            "(_ bv0 0)", "(_ bv0 65)", "(_ bv5)", "(_ bv5 4 x)",
            "((_ foo 1) x)", "((_ extract 1 0))", "((_ extract 1 0) p)",
            // Sorts cannot be mixed and arities are fixed.
            "(bvadd x true)", "(bvadd x p)", "(not x)", "(and x y)", "(or p)",
            "(ite x x x)", "(ite p x true)", "(= x p)", "(bvadd x)",
            "(= x)", "(bvult x)", "(distinct p)", "(concat x)", "(f x)",
            "(let ((a #b0) (a #b1)) a)", "(let ((a b) (b #b1)) a)",
            "(let ((bvadd #b0)) bvadd)", "(exists ((z (_ BitVec 3))) (= z x))"}) {
        rejects(text);
    }
}

void bitblast_wide() {
    const bv_solver::Environment env{{"x", 17}, {"y", 17}};
    const auto run = [&](const std::string& constraint, CheckResult expected) {
        const auto terms = parse(constraint);
        const auto result = bv_solver::check(env, terms, 64);
        assert(result.status == expected);
        if (expected == CheckResult::sat) {
            for (const auto& t : terms) assert(bv_solver::value(t, env, result.model) == 1);
            assert(result.model == bv_solver::check(env, terms, 64).model);
        } else assert(result.model.empty());
    };
    run("(= x #b10000000000000001)", CheckResult::sat);
    run("(= x #b10000000000000001) (= x #b00000000000000001)", CheckResult::unsat);
    run("(= (bvadd x #b00000000000000001) #b00000000000000000)", CheckResult::sat);
    run("(= (bvsub x x) #b00000000000000001)", CheckResult::unsat);
    run("(= (bvmul x #b00000000000000000) #b00000000000000001)", CheckResult::unsat);
    run("(= (bvudiv x #b00000000000000000) #b11111111111111111)", CheckResult::sat);
    run("(= (bvurem x #b00000000000000000) x)", CheckResult::sat);
    run("(= (bvsdiv x #b00000000000000000) #b00000000000000001) (bvslt x #b00000000000000000)", CheckResult::sat);
    run("(= (bvashr x #b11111111111111111) #b11111111111111111)", CheckResult::sat);
    run("(bvult x x)", CheckResult::unsat);
    run("(= ((_ rotate_left 3) x) #b00000000000001000)", CheckResult::sat);
    assert(bv_solver::check(env, parse("(= x x)"), 16).status == CheckResult::unknown);
    assert(bv_solver::check(env, parse("(= x x)"), 64, 3).status == CheckResult::unknown);
    const bv_solver::Environment max_width{{"wide", 64}};
    const auto full = bv_solver::check(max_width, parse("(= wide #xffffffffffffffff)"), 64);
    assert(full.status == CheckResult::sat && full.model.at("wide") == UINT64_MAX);
    assert(bv_solver::check(max_width, parse("(bvult wide wide)"), 64).status == CheckResult::unsat);
    for (const auto* comparison : {"bvult", "bvule", "bvugt", "bvuge", "bvslt", "bvsle", "bvsgt", "bvsge"}) {
        const std::string exp = "(" + std::string(comparison) + " x y)";
        for (const auto& pair : {std::pair<std::uint64_t, std::uint64_t>{65536, 0}, {1, 1}, {0, 131071}}) {
            const auto holds = bv_solver::value(parse(exp)[0], env, {{"x", pair.first}, {"y", pair.second}});
            const auto prefix = "(= x " + indexed(pair.first, 17) + ") (= y " + indexed(pair.second, 17) + ") ";
            run(prefix + (holds ? exp : "(not " + exp + ")"), CheckResult::sat);
            run(prefix + (holds ? "(not " + exp + ")" : exp), CheckResult::unsat);
        }
    }

    // Force the bit-blast path while pinning both words; compare each gate
    // against the independently evaluated original BV operation.
    const char* ops[] = {"bvadd", "bvsub", "bvmul", "bvand", "bvor", "bvxor", "bvshl", "bvlshr", "bvashr",
                         "bvudiv", "bvurem", "bvsdiv", "bvsrem", "bvsmod"};
    const std::uint64_t samples[][2] = {{0, 0}, {131071, 0}, {65536, 131071}, {7, 3}, {65539, 2}};
    for (const auto* op : ops) for (const auto& pair : samples) {
        const auto expression = parse("(" + std::string(op) + " x y)")[0];
        const auto expected = bv_solver::value(expression, env, {{"x", pair[0]}, {"y", pair[1]}});
        const auto prefix = "(= x " + indexed(pair[0], 17) + ") (= y " + indexed(pair[1], 17) + ") ";
        run(prefix + "(= (" + op + " x y) " + indexed(expected, 17) + ")", CheckResult::sat);
        run(prefix + "(distinct (" + op + " x y) " + indexed(expected, 17) + ")", CheckResult::unsat);
    }
}

void wide_api_boundary() {
    using namespace bv_solver;
    const Integer high = Integer(1) << 64;
    const auto high65 = literal_wide(65, high);
    const auto at65 = check_wide({{"x", 65}}, parse("(= x " + high65 + ")"));
    assert(at65.status == CheckResult::sat && at65.model.at("x") == high);
    const Integer max128 = (Integer(1) << 128) - Integer(1);
    const Environment env{{"x", 128}};
    const auto high_text = literal_wide(128, high);
    const auto max_text = literal_wide(128, max128);
    assert(width_wide(parse(high_text)[0], env) == 128);
    assert(value_wide(parse(high_text)[0], env, {}) == high);
    assert(value_wide(parse("(_ bv18446744073709551616 128)")[0], env, {}) == high);
    const auto terms = parse("(= x " + high_text + ")");
    const auto result = check_wide(env, terms);
    assert(result.status == CheckResult::sat && result.model.at("x") == high);
    assert(result.model == check_wide(env, terms).model);
    assert(value_wide(terms[0], env, result.model) == Integer(1));
    assert(check_wide(env, parse("(= x " + high_text + ") (distinct x " + high_text + ")")).status == CheckResult::unsat);
    assert(check_wide(env, terms, 127).status == CheckResult::unknown);
    assert(check_wide(env, terms, 128, 1).status == CheckResult::unknown);
    const auto zero = literal_wide(128, Integer{});
    const auto one = literal_wide(128, Integer(1));
    for (const auto& formula : {
        "(= (bvudiv x " + zero + ") " + max_text + ")",
        "(= (bvurem x " + zero + ") x)",
        "(= (bvsdiv x " + zero + ") " + one + ")",
        "(= (bvshl x " + high_text + ") " + zero + ")",
        "(= (bvlshr x " + literal_wide(128, Integer(64)) + ") " + one + ")"}) {
        const auto all = parse("(= x " + (formula.find("bvsdiv") != std::string::npos ? max_text : high_text) + ") " + formula);
        assert(check_wide(env, all).status == CheckResult::sat);
        for (const auto& term : all) assert(value_wide(term, env, {{"x", formula.find("bvsdiv") != std::string::npos ? max128 : high}}) == Integer(1));
    }
    for (const auto& text : {"#b" + std::string(129, '1'), std::string("(_ bv0 129)"),
                             "(concat " + high_text + " #b0)",
                             "((_ zero_extend 1) " + high_text + ")"}) {
        bool rejected = false;
        try { (void)width_wide(parse(text)[0], {}); }
        catch (const Error& e) { rejected = e.category() == ErrorCategory::unsupported && std::string(e.what()).find("128") != std::string::npos; }
        assert(rejected);
    }
    const auto long_zero = "(_ bv" + std::string(100, '0') + "1 128)";
    assert(value_wide(parse(long_zero)[0], {}, {}) == Integer(1));
    const Environment words{{"x", 65}, {"y", 65}};
    const Integer a = (Integer(1) << 64) + Integer(7), b(3);
    const auto left = literal_wide(65, a), right = literal_wide(65, b);
    const BitVector av(65, a), bv(65, b);
    const std::string prefix = "(= x " + left + ") (= y " + right + ") ";
    const auto shifted = parse(prefix + "(= (bvshl y " + literal_wide(65, Integer(64)) + ") " + high65 + ")");
    assert(check_wide(words, shifted, 130).status == CheckResult::sat);
    assert(check_wide(words, parse(prefix + "(distinct (bvshl y " + literal_wide(65, Integer(64)) + ") " + high65 + ")"), 130).status == CheckResult::unsat);
    const std::vector<std::pair<std::string, BitVector>> operations = {
        {"bvadd", av + bv}, {"bvsub", av - bv}, {"bvmul", av * bv},
        {"bvand", av & bv}, {"bvor", av | bv}, {"bvxor", av ^ bv},
        {"bvshl", av.shl(bv)}, {"bvlshr", av.lshr(bv)}, {"bvashr", av.ashr(bv)},
        {"bvudiv", av.udiv(bv)}, {"bvurem", av.urem(bv)},
        {"bvsdiv", av.sdiv(bv)}, {"bvsrem", av.srem(bv)}, {"bvsmod", av.smod(bv)}};
    for (const auto& operation : operations) {
        const auto expr = "(" + operation.first + " x y)";
        const auto expected = literal_wide(65, operation.second.unsigned_value());
        assert(value_wide(parse(expr)[0], words, {{"x", a}, {"y", b}}) == operation.second.unsigned_value());
        const auto positive = check_wide(words, parse(prefix + "(= " + expr + " " + expected + ")"), 130);
        const auto negative = check_wide(words, parse(prefix + "(distinct " + expr + " " + expected + ")"), 130);
        // Quadratic bit-blasts may exhaust the fixed work/gate budget.
        assert(positive.status == CheckResult::sat || positive.status == CheckResult::unknown);
        assert(negative.status == CheckResult::unsat || negative.status == CheckResult::unknown);
        if (positive.status == CheckResult::sat)
            assert(value_wide(parse(expr)[0], words, positive.model) == operation.second.unsigned_value());
        if (positive.status == CheckResult::unknown) assert(positive.model.empty());
        if (negative.status == CheckResult::unknown) assert(negative.model.empty());
    }
    bool rejected = false;
    try { (void)check_wide({{"x", 129}}, {}); }
    catch (const Error& e) { rejected = e.category() == ErrorCategory::unsupported; }
    assert(rejected);
    rejected = false;
    try { (void)value_wide(parse("x")[0], env, {{"x", Integer(1) << 128}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { (void)width_wide(parse("(= #b0 #b00)")[0], {}); }
    catch (const Error&) { rejected = true; }
    assert(rejected);
}

void simultaneous_let() {
    const bv_solver::Environment env{{"x", 3}, {"p", 0}};
    const auto term = parse("(let ((x #b001) (y x)) (and p (= x #b001) (= y #b101)))");
    const bv_solver::Model model{{"x", 5}, {"p", 1}};
    assert(bv_solver::value(term[0], env, model) == 1);
    const auto result = bv_solver::check(env, term);
    assert(result.status == CheckResult::sat && result.model.at("x") == 5);
    assert(bv_solver::check(env, parse("(let ((x #b001)) (= x #b010))")).status == CheckResult::unsat);
    assert(bv_solver::width(parse("(let ((x true)) (let ((x #b00) (y x)) (ite y x #b11)))")[0], env) == 2);
    bool rejected = false;
    try { (void)bv_solver::width(parse("(let ((x #b0)) (bvadd x #b00))")[0], env); }
    catch (const Error&) { rejected = true; }
    assert(rejected);
}

struct ParsedBvProof {
    std::size_t variables = 0;
    std::vector<std::vector<int>> clauses;
    UnsatCertificate certificate;
};

ParsedBvProof parse_bv_proof(const std::string& text) {
    const auto root = parse(text).at(0);
    assert(root.is_list && root.children.size() == 2 && root.children[0].atom == "proof");
    const auto& ref = root.children[1];
    assert(ref.is_list && ref.children.size() == 4 && ref.children[0].atom == "cnf-refutation");
    assert(ref.children[1].children[0].atom == "variables");
    ParsedBvProof proof;
    proof.variables = std::stoul(ref.children[1].children[1].atom);
    assert(ref.children[2].children[0].atom == "clauses");
    for (std::size_t i = 1; i < ref.children[2].children.size(); ++i) {
        std::vector<int> clause;
        for (const auto& pair : ref.children[2].children[i].children) {
            assert(pair.is_list && pair.children.size() == 2);
            const int var = std::stoi(pair.children[0].atom);
            assert(var > 0 && (pair.children[1].atom == "true" || pair.children[1].atom == "false"));
            clause.push_back(pair.children[1].atom == "true" ? var : -var);
        }
        proof.clauses.push_back(std::move(clause));
    }
    assert(ref.children[3].children[0].atom == "preorder");
    for (std::size_t i = 1; i < ref.children[3].children.size(); ++i)
        proof.certificate.preorder.push_back(std::stoi(ref.children[3].children[i].atom));
    return proof;
}

void bv_proofs() {
    Session s;
    auto replies = s.execute("(set-option :produce-proofs true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 3))(assert (= (bvadd x #b001) #b000))"
        "(check-sat-assuming ((distinct x #b111)))");
    assert(replies.size() == 1 && replies[0].text == "unsat");
    bool rejected = false;
    try { s.execute("(get-proof)"); }
    catch (const Error& e) { rejected = e.category() == ErrorCategory::semantic; }
    assert(rejected);
    replies = s.execute("(push 1)(assert (distinct x #b111))(check-sat)(get-proof)(get-proof)");
    assert(replies.size() == 3 && replies[0].text == "unsat");
    assert(replies[1].text == replies[2].text);
    assert(std::get<ProofResponse>(replies[1].payload).independently_checked);
    auto proof = parse_bv_proof(replies[1].text);
    assert(check_unsat_certificate(proof.variables, proof.clauses, proof.certificate));
    assert(!check_unsat_certificate(proof.variables, proof.clauses, {}));
    assert(!check_unsat_certificate(proof.variables, proof.clauses, proof.certificate, 0));
    auto malformed = proof.certificate;
    malformed.preorder.push_back(0);
    assert(!check_unsat_certificate(proof.variables, proof.clauses, malformed));
    auto clauses = proof.clauses;
    clauses.push_back({static_cast<int>(proof.variables + 1)});
    assert(!check_unsat_certificate(proof.variables, clauses, proof.certificate));
    assert(s.execute("(pop 1)(check-sat)").at(0).text == "sat");
    rejected = false;
    try { s.execute("(get-proof)"); }
    catch (const Error& e) { rejected = e.category() == ErrorCategory::semantic; }
    assert(rejected);

    // Both the enumeration and bit-blast decision paths can be certified.
    Session wide;
    replies = wide.execute("(set-option :produce-proofs true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 17))(assert (distinct x x))(check-sat)(get-proof)");
    assert(replies[0].text == "unsat");
    proof = parse_bv_proof(replies[1].text);
    assert(check_unsat_certificate(proof.variables, proof.clauses, proof.certificate));

    auto cert = bv_solver::check_certified({}, parse("false"), 0, 100000, 0);
    assert(cert.result.status == CheckResult::unsat && !cert.certificate);
    cert = bv_solver::check_certified({}, parse("false"), 0, 100000, 100000);
    assert(cert.result.status == CheckResult::unsat && cert.certificate);
    assert(check_unsat_certificate(cert.variables, cert.clauses, *cert.certificate));
    assert(bv_solver::check_certified({}, parse("false"), 0, 0, 100000).result.status == CheckResult::unknown);
    assert(bv_solver::check_certified({{"x", 1}}, parse("(= x #b0)"), 0).result.status == CheckResult::unknown);

    // Locate a budget sufficient for the normal search but insufficient for
    // proof construction or independent checking, without relying on counts.
    bool exhausted = false;
    for (std::size_t budget = 1; budget < 500 && !exhausted; ++budget) {
        SatLimits limits; limits.max_work = budget;
        Session limited(64, limits);
        auto r = limited.execute("(set-option :produce-proofs true)(set-logic QF_BV)"
                                 "(assert false)(check-sat)");
        if (r.at(0).text != "unsat") continue;
        try { limited.execute("(get-proof)"); }
        catch (const Error& e) {
            assert(e.category() == ErrorCategory::unsupported);
            exhausted = true;
            assert(limited.last_bv_result()->status == CheckResult::unsat);
        }
    }
    assert(exhausted);
}

void session_commands() {
    Session s;
    auto replies = s.execute("(set-option :produce-models true) (set-logic QF_BV) (declare-const |x y| (_ BitVec 3))"
                             "(declare-fun b () Bool) (assert (and b (= (bvadd |x y| #b001) #b000)))"
                             "(check-sat) (get-model) (get-value ((bvnot |x y|) b))");
    assert(replies.size() == 3 && replies[0].text == "sat");
    assert(replies[1].text.find("|x y| () (_ BitVec 3) #b111") != std::string::npos);
    assert(replies[1].text.find("b () Bool true") != std::string::npos);
    assert(replies[2].text.find("#b000") != std::string::npos);
    const auto& x = std::get<BVModelResponse>(replies[1].payload).bindings.at("x y");
    assert(x.width == 3 && x.value == 7);
    const auto& values = std::get<BVValuesResponse>(replies[2].payload).bindings;
    assert(values.at(0).second.width == 3 && values.at(0).second.value == 0);
    assert(values.at(1).second.width == 0 && values.at(1).second.value == 1);
    assert(s.last_bv_result()->model.at("x y") == 7);
    assert(s.last_result().status == CheckResult::unknown);
    for (const auto* bad : {"(assert #b0)", "(assert (= b #b1))",
                            "(assert (= (bvadd |x y| #b11) #b000))",
                            "(assert (bvule |x y| true))",
                            "(declare-const z (_ BitVec 4097))"}) {
        bool rejected = false;
        try { s.execute(bad); } catch (const Error&) { rejected = true; }
        assert(rejected);
        assert(s.execute("(get-model)").at(0).text == replies[1].text);
    }
    replies = s.execute("(push 1) (assert (let ((a |x y|) (b false)) (= a #b111))) (check-sat) (pop 1)");
    assert(replies.size() == 1 && replies[0].text == "sat");
    replies = s.execute("(push 1) (assert (= |x y| #b000)) (check-sat) (pop 1) (check-sat)");
    assert(replies.size() == 2 && replies[0].text == "unsat" && replies[1].text == "sat");
    // The session now reaches the bit-blasted backend above 16 bits.
    replies = s.execute("(declare-const wide (_ BitVec 17)) (assert (= wide wide)) (check-sat)");
    assert(replies.at(0).text == "sat");
}

// Script-level responses must agree with the direct bv_solver path for the
// wrapped decimal literals, bvcomp, and the bit-blasted 17-bit search.
void session_path_agrees_with_api() {
    const char* terms[] = {
        "(_ bv21 4)", "(_ bv00021 4)", "(= (_ bv21 4) #b0101)",
        "(bvcomp #b0001 #b0001)", "(bvcomp #b0001 #b0000)",
        "(bvudiv #b1000 #b0000)", "(bvsdiv #b1000 #b1111)",
        "(bvshl #b0001 (_ bv4 4))", "((_ rotate_left 5) #b0011)",
        "((_ extract 3 0) #b1010)", "(concat #b1 #b010)",
        "(ite true #b1 #b0)", "(bvult #b1000 #b0111)", "(= #b1 #b1)"
    };
    std::string script = "(set-option :produce-models true)(set-logic QF_BV)"
                         "(assert true)(check-sat)(get-value (";
    for (const auto* text : terms) script += std::string(text) + " ";
    script += "))";
    Session session;
    const auto replies = session.execute(script);
    assert(replies.size() == 2 && replies[0].text == "sat");
    const auto& bindings = std::get<BVValuesResponse>(replies[1].payload).bindings;
    assert(bindings.size() == sizeof(terms) / sizeof(terms[0]));
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const auto term = parse(terms[i]).front();
        const unsigned w = bv_solver::width(term, {});
        const auto v = bv_solver::value(term, {}, {});
        assert(bindings[i].second.width == w && bindings[i].second.value == v);
        assert(replies[1].text.find("(" + print(term) + " " + bv_solver::literal(w, v) + ")")
               != std::string::npos);
    }

    const auto ground = parse("(= (_ bv21 4) #b0101) (= (bvcomp #b1 #b1) #b1)"
                              " (= (bvudiv #b1000 #b0000) #b1111)");
    assert(bv_solver::check({}, ground).status == CheckResult::sat);
    Session ground_session;
    const auto ground_replies = ground_session.execute("(set-logic QF_BV)"
        "(assert (= (_ bv21 4) #b0101))(assert (= (bvcomp #b1 #b1) #b1))"
        "(assert (= (bvudiv #b1000 #b0000) #b1111))(check-sat)");
    assert(ground_replies.size() == 1 && ground_replies[0].text == "sat");

    const std::string prefix = "(set-option :produce-models true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 17))(declare-const y (_ BitVec 17))"
        "(assert (= x (_ bv131071 17)))(assert (= y ";
    const std::string suffix = "))(assert (= (bvcomp x y) #b1))(check-sat)";
    Session equal;
    assert(equal.execute(prefix + "(_ bv131071 17)" + suffix).at(0).text == "sat");
    assert(equal.last_bv_result()->model.at("x") == 131071);
    assert(equal.last_bv_result()->model.at("y") == 131071);
    const bv_solver::Environment env{{"x", 17}, {"y", 17}};
    const auto direct = bv_solver::check(env,
        parse("(= x (_ bv131071 17)) (= y (_ bv131071 17)) (= (bvcomp x y) #b1)"), 64);
    assert(direct.status == CheckResult::sat && direct.model.at("x") == 131071);
    Session unequal;
    assert(unequal.execute(prefix + "(_ bv131070 17)" + suffix).at(0).text == "unsat");

    // bvcomp has width 1, so it is not an assertion; bv2nat returns Int and
    // int2bv takes Int, outside this QF_BV tape's Bool/BitVec sorts, so both
    // stay unsupported errors.
    for (const char* text : {"(assert (bvcomp #b1 #b1))", "(assert (bv2nat #b0))",
                             "(assert ((_ int2bv 4) 1))"}) {
        Session rejected;
        bool seen = false;
        try { rejected.execute(std::string("(set-logic QF_BV)") + text); }
        catch (const Error& e) {
            seen = true;
            const std::string source(text);
            if (source.find("bv2nat") != std::string::npos ||
                source.find("int2bv") != std::string::npos)
                assert(e.category() == ErrorCategory::unsupported);
        }
        assert(seen);
        assert(rejected.execute("(check-sat)").at(0).text == "sat");
    }
}

// End-to-end literal widths and an exhausted Session/direct check that must
// agree on unknown without emitting a model.
void session_exhaustion_and_literal_boundaries() {
    const std::string huge = "(_ bv" + std::string(300, '9') + " 4)";
    const std::string leading = "(_ bv" + std::string(100, '0') + "21 4)";
    const std::vector<std::string> terms = {huge, leading, "#b0000", "#x00"};
    std::string script = "(set-option :produce-models true)(set-logic QF_BV)"
                         "(assert true)(check-sat)(get-value (";
    for (const auto& text : terms) script += text + " ";
    script += "))";
    Session session;
    const auto replies = session.execute(script);
    assert(replies.size() == 2 && replies[0].text == "sat");
    const auto& bindings = std::get<BVValuesResponse>(replies[1].payload).bindings;
    assert(bindings.size() == terms.size());
    for (std::size_t i = 0; i < terms.size(); ++i) {
        const auto term = parse(terms[i]).front();
        const unsigned w = bv_solver::width(term, {});
        const auto v = bv_solver::value(term, {}, {});
        assert(bindings[i].second.width == w && bindings[i].second.value == v);
        assert(replies[1].text.find("(" + print(term) + " " + bv_solver::literal(w, v) + ")")
               != std::string::npos);
    }
    assert(bindings[0].second.value == 15 && bindings[1].second.value == 5);
    assert(bindings[2].second.width == 4 && bindings[3].second.width == 8);

    for (const std::string text : {std::string("#b") + std::string(4097, '1'),
                                   std::string("#x") + std::string(1025, '0')}) {
        Session rejected;
        bool seen = false;
        try { rejected.execute("(set-option :produce-models true)(set-logic QF_BV)"
            "(assert true)(check-sat)(get-value (" + text + "))"); }
        catch (const Error& e) {
            seen = true;
            assert(e.category() == ErrorCategory::unsupported);
        }
        assert(seen);
        assert(rejected.execute("(check-sat)").at(0).text == "sat");
    }

    SatLimits limits;
    limits.max_work = 3;
    Session limited(64, limits);
    const auto exhausted = limited.execute("(set-option :produce-models true)(set-logic QF_BV)"
        "(declare-const x (_ BitVec 17))(assert (= x x))(check-sat)");
    assert(exhausted.size() == 1 && exhausted[0].text == "unknown");
    const bv_solver::Environment env{{"x", 17}};
    const auto direct = bv_solver::check(env, parse("(= x x)"), 64, limits.max_work);
    assert(direct.status == CheckResult::unknown && direct.model.empty());
    assert(limited.last_bv_result());
    assert(limited.last_bv_result()->status == CheckResult::unknown);
    assert(limited.last_bv_result()->model.empty());
    assert(limited.last_bv_result()->reason == direct.reason);
    assert(limited.execute("(get-model)").back().kind == ResponseKind::model);
}
}

void wide_session_queries() {
    Session session(SyntaxMode::smtlib26);
    const auto high = Integer(1) << 128;
    const std::string literal = bv_solver::literal_arbitrary(129, high);
    session.execute("(set-option :produce-models true)(set-option :produce-assignments true)"
                    "(set-option :produce-unsat-cores true)(set-option :produce-unsat-assumptions true)"
                    "(set-logic QF_BV)(define-sort Word () (_ BitVec 129))(declare-const x Word)"
                    "(assert (! (= x " + literal + ") :named high))");
    assert(session.execute("(check-sat)").back().text == "sat");
    assert(!session.last_bv_result() && session.last_wide_bv_result()->model.at("x") == high);
    const auto model = session.execute("(get-model)").back();
    assert(std::get<WideBVModelResponse>(model.payload).bindings.at("x").value == high);
    const auto values = session.execute("(get-value (x ((_ extract 128 128) x)))").back();
    const auto& pairs = std::get<WideBVValuesResponse>(values.payload).bindings;
    assert(pairs[0].second.value == high && pairs[1].second.value == 1);
    assert(session.execute("(get-assignment)").back().text == "((high true))");
    assert(session.execute("(check-sat-assuming ((not high)))(get-unsat-assumptions)").back().text
           == "((not high))");
    session.execute("(push 1)(assert (! (distinct x " + literal + ") :named low))");
    assert(session.execute("(check-sat)(get-unsat-core)").back().text == "(high low)");
    assert(session.execute("(pop 1)(check-sat)").back().text == "sat");

    Session ground(SyntaxMode::smtlib26);
    ground.execute("(set-option :produce-proofs true)(set-logic QF_BV)"
                   "(assert (distinct (concat #xffffffffffffffff #b1) (_ bv36893488147419103231 65)))");
    const auto proof = ground.execute("(check-sat)(get-proof)");
    assert(proof[0].text == "unsat");
    const auto parsed = parse_bv_proof(proof[1].text);
    assert(check_unsat_certificate(parsed.variables, parsed.clauses, parsed.certificate));

    // The source is small but a tape that duplicates each let RHS is huge.
    Session shared(SyntaxMode::smtlib26);
    shared.execute("(set-option :produce-models true)(set-logic QF_BV)");
    std::string prefix = "(let ((v0 #b1)) ";
    for (int i = 1; i < 18; ++i) {
        const auto v = "v" + std::to_string(i - 1);
        prefix += "(let ((v" + std::to_string(i) + " (bvand " + v + " " + v + "))) ";
    }
    const auto term = prefix + "v17" + std::string(18, ')');
    shared.execute("(assert (= " + term + " #b1))");
    assert(shared.execute("(check-sat)").back().text == "unknown");
    const auto val = shared.execute("(get-value (" + term + "))").back();
    assert(std::get<BVValuesResponse>(val.payload).bindings[0].second.value == 1);
}

#include "libsynth_corpus.hpp"

int main() {
    libsynth_corpus::exercise();
    wide_session_queries();
    exhaustive_small_values();
    search_and_budget();
    width_and_input_limits();
    source_witness_validation();
    core_shapes_and_fixed_size_values();
    differential_against_bitvector();
    symbolic_search_agrees_with_enumeration();
    differential_search_over_random_terms();
    sort_and_index_errors();
    simultaneous_let();
    bitblast_wide();
    wide_api_boundary();
    bv_proofs();
    session_commands();
    session_path_agrees_with_api();
    session_exhaustion_and_literal_boundaries();
}
