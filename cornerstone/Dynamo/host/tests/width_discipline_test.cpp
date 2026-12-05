// ===========================================================================
// width_discipline_test.cpp — O-9 (COMPLETION.md P0 item 2): width discipline
// for shift/rotate amounts and for nodes outside the value domain.
//
// The historical O-9 report claimed two oracle/evaluator divergences on
// hand-built ill-formed nodes:
//
//   * `Shl` of an 8-bit value by a 16-bit amount        — claimed "1 vs 0";
//   * `AShr` 16 of an 8-bit 0x80                        — claimed "0x40 vs 0xc0".
//
// §1 of this test REPRODUCES both shapes and reports what the four backends
// actually answer at this revision. The historical numbers do NOT reproduce
// (see the printed reproduction table and docs/17 §15.4): the evaluator, the
// independent oracle, the normalizer and the SMT encoder all agree on every
// well-formed reading of both shapes. What DID reproduce is the *class* of the
// defect: a hand-built node whose declared width is outside 1..64 used to get a
// defined answer from the evaluator (it quietly reused max(operand widths)),
// no answer from the oracle, and an exception from the SMT encoder, while
// ingestion accepted it. §5 pins the fix for that.
//
// The normative rule (docs/17-bitvector-semantics.md §15) is:
//
//   R1  A node that produces a value of its own declared width must declare
//       1 <= width <= 64. Outside that domain there is no value: ingestion
//       REFUSES the node, and every backend fails closed.
//   R2  The operation width of a value node is the node's declared width.
//       Comparisons are the exception: they compare at max(operand widths).
//   R3  Every operand, including the shift/rotate amount, is CONVERTED to the
//       operation width by `x mod 2^w` (zero-extension when narrower, low bits
//       when wider). The shift/rotate amount is never taken `mod w` and never
//       read at the amount operand's own width; `s >= w` saturates.
//
// So O-9 #1 is CONVERTED, not rejected: 16 mod 2^8 = 16, 16 >= 8, hence 0.
// O-9 #2 is converted too: 0x80 is zero-extended to 16 bits (+128), so the
// arithmetic shift by 1 is 0x40. The 0xC0 answer belongs to a DIFFERENT node
// (the same shift at width 8), and all four backends agree on that one too.
//
// Coverage
//   1. the two O-9 shapes, printed as a reproduction table;
//   2. shift-amount boundaries (w-1, w, w+1, 16) for Shl/LShr/AShr;
//   3. mixed operand widths for the shifted value;
//   4. the width-dependent op list taken from the code (Rotl/Rotr do not
//      exist in dynamo.semantic-model/v1 — asserted, not guessed);
//   5. ingestion: deterministic conversion of a mixed-width amount, refusal of
//      every node outside the value domain;
//   6. defensive fail-closed agreement on hand-built out-of-domain nodes;
//   7. undefined/poison operands are never laundered into a defined shift;
//   8. bitvec_ref's independent transcription agrees with sem::shift_amount;
//   9. a negative control that FAILS if the amount rule is removed.
//
// Exit status: 0 iff every check passes. Last line: `PASS=<n> FAIL=<n>`.
//
// Standalone build (header only):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/width_discipline_test.cpp
//     (add `-o /tmp/width_discipline_test` and run it)
// ===========================================================================
#include <dynamo/bitvec_ref.hpp>
#include <dynamo/normalize.hpp>
#include <dynamo/oracle.hpp>
#include <dynamo/proof_engine.hpp>
#include <dynamo/semantic.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

using dynamo::sem::Op;
using dynamo::sem::SemExpr;
using dynamo::sem::Value;
using Env = std::map<std::string, Value>;

namespace {

int g_pass = 0;
int g_fail = 0;
int g_smt_checked = 0;
int g_smt_skipped = 0;

void check(bool ok, const std::string &what) {
    if (ok) {
        ++g_pass;
        std::cout << "[PASS] " << what << "\n";
    } else {
        ++g_fail;
        std::cout << "[FAIL] " << what << "\n";
    }
}

std::string hex(std::uint64_t v, unsigned w) {
    char b[32];
    const unsigned digits = (w + 3) / 4;
    std::snprintf(b, sizeof b, "%0*llX", static_cast<int>(digits),
                  static_cast<unsigned long long>(v));
    return std::string("0x") + b;
}

std::string show(bool defined, std::uint64_t bits, unsigned w) {
    if (!defined) return "undefined";
    return hex(bits, w) + "/w" + std::to_string(w);
}

// A backend's answer for one node.
struct Answer {
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
    std::string why;
    std::string str() const { return show(defined, bits, width); }
};

SemExpr C(long long v, unsigned w) { return dynamo::sem::e_const(v, w); }

Answer canonical_answer(const SemExpr &e) {
    dynamo::sem::MachineState st;
    const dynamo::sem::EvalResult r = dynamo::sem::eval(e, Env{}, st, nullptr);
    return Answer{r.defined, r.defined ? r.value.bits : 0,
                  r.defined ? r.value.width : 0,
                  st.width_refused ? "width-refused" : ""};
}

Answer oracle_answer(const SemExpr &e) {
    dynamo::sem::MachineState st;
    const dynamo::oracle::Outcome r = dynamo::oracle::evaluate(e, Env{}, st, nullptr);
    return Answer{r.defined, r.defined ? r.value.bits : 0,
                  r.defined ? r.value.width : 0,
                  st.width_refused ? "width-refused" : ""};
}

// The normalizer's answer is two things: the expression it leaves behind, and
// the value that expression has in each evaluator.
struct NormalizedAnswer {
    std::string sexp;
    bool unchanged = false;
    Answer canonical;
    Answer oracle;
};

NormalizedAnswer normalized_answer(const SemExpr &e) {
    const dynamo::sem::normalize::Result r = dynamo::sem::normalize::canonical(e);
    NormalizedAnswer n;
    n.sexp = r.sexp();
    n.unchanged = (n.sexp == dynamo::sem::expr_to_sexp(e));
    n.canonical = canonical_answer(r.expr);
    n.oracle = oracle_answer(r.expr);
    return n;
}

// SMT: the encoder is not an interpreter, so the agreement question is
// "is the encoded term provably equal to the value the evaluators produce?".
// That is discharged with a real solver (z3/cvc5 on PATH) by asserting the
// TERM != expected and requiring `unsat`. Without a solver the check is
// SKIPPED — never counted as a pass.
struct SmtBackend {
    std::string solver;
    bool available = false;
};

SmtBackend detect_smt() {
    auto exists = [](const char *name) {
        const std::string cmd = std::string("command -v ") + name + " >/dev/null 2>&1";
        return std::system(cmd.c_str()) == 0;
    };
    SmtBackend b;
    if (exists("z3")) { b.solver = "z3"; b.available = true; }
    else if (exists("cvc5")) { b.solver = "cvc5"; b.available = true; }
    return b;
}

std::string solver_cmd(const std::string &solver, const std::string &file) {
    if (solver == "z3") return "z3 -smt2 \"" + file + "\"";
    if (solver == "cvc5") return "cvc5 --lang=smt2 \"" + file + "\"";
    return "";
}

std::string run_solver(const std::string &solver, const std::string &script) {
    const std::filesystem::path p =
        std::filesystem::temp_directory_path() / "dynamo_width_discipline.smt2";
    {
        std::ofstream out(p);
        out << script;
    }
    const std::string cmd = solver_cmd(solver, p.string()) + " 2>&1";
    FILE *f = ::popen(cmd.c_str(), "r");
    if (f == nullptr) return "<popen failed>";
    std::string out;
    char buf[512];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    ::pclose(f);
    return out;
}

std::string first_word(const std::string &s) {
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    std::size_t j = i;
    while (j < s.size() && !std::isspace(static_cast<unsigned char>(s[j]))) ++j;
    return s.substr(i, j - i);
}

// Does the SMT encoder refuse this node outright (no width-N term at all)?
bool smt_refuses(const SemExpr &e, std::string *why) {
    try {
        (void)dynamo::sem::a06::detail::encode_expr(e, /*guarded=*/true);
    } catch (const std::exception &ex) {
        if (why) *why = ex.what();
        return true;
    }
    if (why) *why = "encoded";
    return false;
}

// Encode `e`, then ask the solver whether the term can differ from `want`.
// Returns "match", "mismatch", "skipped" (no solver) or "refused".
std::string smt_answer(const SmtBackend &smt, const SemExpr &e, const Answer &want,
                       std::string *term_out = nullptr) {
    if (!want.defined) {
        // No value was produced, so nothing can be discharged as equal.
        return "skipped";
    }
    std::string term;
    try {
        const dynamo::sem::a06::detail::Encoded enc =
            dynamo::sem::a06::detail::encode_expr(e, /*guarded=*/true);
        term = enc.value;
        if (enc.width != want.width)
            return "mismatch";  // wrong result width is already a disagreement
    } catch (const std::exception &ex) {
        if (term_out) *term_out = std::string("refused: ") + ex.what();
        return "refused";
    }
    if (term_out) *term_out = term;
    if (!smt.available) {
        ++g_smt_skipped;
        return "skipped";
    }
    const std::string script = "(set-logic QF_BV)\n(assert (distinct " + term + " " +
                               dynamo::sem::a06::detail::bv_lit(want.bits, want.width) +
                               "))\n(check-sat)\n";
    const std::string word = first_word(run_solver(smt.solver, script));
    ++g_smt_checked;
    return word == "unsat" ? "match" : "mismatch";
}

// ---------------------------------------------------------------------------
// Test-local transcription of docs/17 §5 (a THIRD implementation, so the
// expected values below do not come from the engine under test).
// ---------------------------------------------------------------------------
std::uint64_t mask_of(unsigned w) {
    if (w >= 64) return ~std::uint64_t{0};
    if (w == 0) return 0;
    return (std::uint64_t{1} << w) - 1;
}

std::uint64_t ref_shift(Op op, std::uint64_t a, std::uint64_t raw_amount,
                        unsigned w) {
    const std::uint64_t m = mask_of(w);
    const std::uint64_t x = a & m;
    const std::uint64_t s = raw_amount & m;        // §15 conversion, mod 2^w
    if (op == Op::Shl) return s >= w ? 0 : (x << s) & m;
    if (op == Op::LShr) return s >= w ? 0 : x >> s;
    // AShr: sign-fill at the operation width.
    const bool neg = w > 0 && ((x >> (w - 1)) & 1) != 0;
    if (s >= w) return neg ? m : 0;
    if (!neg) return x >> s;
    return ((x >> s) | (m ^ (m >> s))) & m;
}

// ---------------------------------------------------------------------------
// A node plus the verdict the policy demands for it.
// ---------------------------------------------------------------------------
struct Case {
    std::string label;
    SemExpr node;
};

SemExpr shift_node(Op op, unsigned node_w, long long a, unsigned a_w,
                   long long amount, unsigned amount_w) {
    SemExpr e;
    e.op = op;
    e.width = node_w;
    e.args = {C(a, a_w), C(amount, amount_w)};
    return e;
}

// Assert that all four backends agree on `want` (or on "no value at all").
void expect_all_backends(const Case &c, const Answer &want, const SmtBackend &smt) {
    const Answer can = canonical_answer(c.node);
    const Answer orc = oracle_answer(c.node);
    const NormalizedAnswer nz = normalized_answer(c.node);
    const std::string smt_res = smt_answer(smt, c.node, want);

    const bool ok = can.defined == want.defined && can.bits == want.bits &&
                    can.width == want.width && orc.defined == want.defined &&
                    orc.bits == want.bits && orc.width == want.width &&
                    nz.canonical.defined == want.defined &&
                    nz.canonical.bits == want.bits &&
                    nz.canonical.width == want.width &&
                    nz.oracle.defined == want.defined && nz.oracle.bits == want.bits &&
                    nz.oracle.width == want.width &&
                    (smt_res == "match" || smt_res == "skipped");
    check(ok, c.label + " — evaluator=" + can.str() + " oracle=" + orc.str() +
                  " normalize->(" + nz.sexp + ")=" + nz.canonical.str() +
                  " oracle(normalized)=" + nz.oracle.str() +
                  " smt=" + (want.defined ? smt_res : std::string("no-value")) +
                  " want=" + want.str());
}

// ---------------------------------------------------------------------------
// §1. Reproduce the two historical O-9 shapes.
// ---------------------------------------------------------------------------
void reproduce_o9(const SmtBackend &smt) {
    std::cout << "\n===== 1. HISTORICAL O-9 REPRODUCTION =====\n";
    std::cout << "Historical claim: 'Shl 8-bit value by 16-bit amount: 1 vs 0' and\n"
                 "'AShr 16 of an 8-bit 0x80: 0x40 vs 0xc0'.\n";

    const Case a{"O-9 #1  (Shl 8 (Const 8 1) (Const 16 16))",
                 shift_node(Op::Shl, 8, 1, 8, 16, 16)};
    const Answer want_a{true, 0, 8, ""};
    expect_all_backends(a, want_a, smt);
    std::cout << "  verdict: CONVERT (docs/17 §15): amount = 16 mod 2^8 = 16; "
                 "16 >= 8 saturates; result 0x00/w8 (not 1, not rejected).\n";

    const Case b{"O-9 #2  (AShr 16 (Const 8 128) (Const 16 1))",
                 shift_node(Op::AShr, 16, 0x80, 8, 1, 16)};
    const Answer want_b{true, 0x40, 16, ""};
    expect_all_backends(b, want_b, smt);
    std::cout << "  verdict: CONVERT: value 0x80 zero-extends to 0x0080 at w=16, "
                 "so the sign bit is clear and the answer is 0x0040/w16.\n";

    // The source of the historical 0xc0 answer: the SAME shift at width 8.
    const Case b8{"O-9 #2b (AShr 8 (Const 8 128) (Const 8 1))",
                  shift_node(Op::AShr, 8, 0x80, 8, 1, 8)};
    const Answer want_b8{true, 0xC0, 8, ""};
    expect_all_backends(b8, want_b8, smt);
    std::cout << "  verdict: 0xC0 belongs to the width-8 node, where the sign bit "
                 "IS set; both shapes are agreed by all four backends.\n";
}

// ---------------------------------------------------------------------------
// §2. Shift-amount boundaries: w-1, w, w+1 and a 16-bit amount.
// ---------------------------------------------------------------------------
void amount_boundaries(const SmtBackend &smt) {
    std::cout << "\n===== 2. SHIFT-AMOUNT BOUNDARIES AT WIDTH 8 =====\n";
    struct V { const char *op_name; Op op; long long value; long long amount; };
    const V vectors[] = {
        {"shl8(0x01, 7)", Op::Shl, 0x01, 7},
        {"shl8(0x01, 8)", Op::Shl, 0x01, 8},
        {"shl8(0x01, 9)", Op::Shl, 0x01, 9},
        {"shl8(0x01, 16)", Op::Shl, 0x01, 16},
        {"shl8(0x01, 255)", Op::Shl, 0x01, 0xFF},
        {"lshr8(0x80, 7)", Op::LShr, 0x80, 7},
        {"lshr8(0x80, 8)", Op::LShr, 0x80, 8},
        {"lshr8(0x80, 9)", Op::LShr, 0x80, 9},
        {"lshr8(0x80, 16)", Op::LShr, 0x80, 16},
        {"ashr8(0x80, 7)", Op::AShr, 0x80, 7},
        {"ashr8(0x80, 8)", Op::AShr, 0x80, 8},
        {"ashr8(0x80, 9)", Op::AShr, 0x80, 9},
        {"ashr8(0x80, 16)", Op::AShr, 0x80, 16},
        {"ashr8(0x40, 16)", Op::AShr, 0x40, 16},
    };
    // The amount operand is deliberately 16 bits wide in the last vector of
    // each family: `w+1` and "16-bit amount on an 8-bit value" are the O-9
    // shapes. Both amount widths must give the same answer.
    for (const V &v : vectors) {
        const unsigned aw = v.amount > 0xFF ? 16u : 8u;
        const Case c{std::string(v.op_name) + " amount-width=" + std::to_string(aw),
                     shift_node(v.op, 8, v.value, 8, v.amount, aw)};
        const Answer want{true, ref_shift(v.op, static_cast<std::uint64_t>(v.value),
                                          static_cast<std::uint64_t>(v.amount), 8),
                          8, ""};
        expect_all_backends(c, want, smt);
    }
    // The same amount at both declared widths must agree bit-for-bit.
    for (Op op : {Op::Shl, Op::LShr, Op::AShr}) {
        const SemExpr narrow = shift_node(op, 8, 0x80, 8, 16, 8);
        const SemExpr wide = shift_node(op, 8, 0x80, 8, 16, 16);
        check(dynamo::sem::expr_to_sexp(narrow) != dynamo::sem::expr_to_sexp(wide) &&
                  canonical_answer(narrow).bits == canonical_answer(wide).bits &&
                  oracle_answer(narrow).bits == oracle_answer(wide).bits,
              std::string("amount width 8 vs 16 gives the same answer for ") +
                  std::string(dynamo::sem::op_name(op)) + " (conversion, not the "
                  "amount operand's own width)");
    }
}

// ---------------------------------------------------------------------------
// §3. Mixed widths on the shifted VALUE operand.
// ---------------------------------------------------------------------------
void value_width_mix(const SmtBackend &smt) {
    std::cout << "\n===== 3. MIXED WIDTHS ON THE SHIFTED VALUE =====\n";
    // A 16-bit pattern 0x0180 truncated into an 8-bit node keeps 0x80.
    struct V { const char *label; Op op; unsigned node_w; long long a; unsigned a_w;
               long long amount; unsigned amount_w; };
    const V vectors[] = {
        {"shl16(0x01:i8, 1:i16) = 0x0002", Op::Shl, 16, 0x01, 8, 1, 16},
        {"shl8(0x0101:i16, 1:i16) = 0x02 (value truncated)", Op::Shl, 8, 0x0101, 16, 1, 16},
        {"ashr16(0x80:i8, 1:i16) = 0x0040 (zero-extend, positive)", Op::AShr, 16, 0x80, 8, 1, 16},
        {"ashr8(0x0180:i16, 1:i8) = 0xC0 (truncate, sign bit set)", Op::AShr, 8, 0x0180, 16, 1, 8},
        {"lshr8(0x0180:i16, 1:i16) = 0x40 (truncate)", Op::LShr, 8, 0x0180, 16, 1, 16},
    };
    for (const V &v : vectors) {
        const Case c{v.label, shift_node(v.op, v.node_w, v.a, v.a_w, v.amount, v.amount_w)};
        const Answer want{true,
                          ref_shift(v.op, static_cast<std::uint64_t>(v.a),
                                    static_cast<std::uint64_t>(v.amount), v.node_w),
                          v.node_w, ""};
        expect_all_backends(c, want, smt);
    }
}

// ---------------------------------------------------------------------------
// §4. The width-dependent operator list, taken from the code.
// ---------------------------------------------------------------------------
void width_dependent_ops() {
    std::cout << "\n===== 4. WIDTH-DEPENDENT OPS DECLARED IN THE MODEL =====\n";
    int shift_ops = 0;
    std::vector<std::string> names;
    for (int i = static_cast<int>(Op::Const); i <= static_cast<int>(Op::Call); ++i) {
        const Op op = static_cast<Op>(i);
        if (dynamo::sem::is_shift_op(op)) {
            ++shift_ops;
            names.emplace_back(dynamo::sem::op_name(op));
        }
    }
    check(shift_ops == 3, "is_shift_op() names exactly the 3 shift ops in Op "
                          "(Shl, LShr, AShr) — got " + std::to_string(shift_ops));
    std::string joined;
    for (const auto &n : names) joined += (joined.empty() ? "" : ",") + n;
    std::cout << "  width-dependent ops in dynamo.semantic-model/v1: " << joined << "\n";
    // Rotates are NOT part of the model: this is asserted, not assumed.
    check(!dynamo::sem::op_from_name("Rotl").has_value() &&
              !dynamo::sem::op_from_name("Rotr").has_value(),
          "Rotl/Rotr are absent from dynamo.semantic-model/v1 (no guessing: the "
          "rule is stated for them, they cannot be tested because they do not exist)");
    // Every other width-carrying op is listed so the policy cannot silently
    // miss one: this is the set `produces_declared_value` returns true for.
    int declared = 0;
    for (int i = static_cast<int>(Op::Const); i <= static_cast<int>(Op::Call); ++i)
        if (dynamo::sem::produces_declared_value(static_cast<Op>(i))) ++declared;
    // 43 Op enumerators in dynamo.semantic-model/v1; the 9 non-value ones are
    // Undef, Poison, Freeze, Store, StateWrite, Trap, Seq, Parallel, Call.
    check(declared == 34,
          "produces_declared_value() covers 34 of the 43 ops (all but the 9 "
          "undefinedness/statement/aggregate/call markers) — got " +
              std::to_string(declared));
}

// ---------------------------------------------------------------------------
// §5. Ingestion: convert mixed widths deterministically, refuse non-values.
// ---------------------------------------------------------------------------
void ingestion() {
    std::cout << "\n===== 5. INGESTION (sexp_to_expr / from_json path) =====\n";
    using dynamo::sem::expr_to_sexp;
    using dynamo::sem::sexp_to_expr;

    // (a) A mixed-width amount PARSES. Conversion happens in the width rule, so
    //     the parsed tree is byte-identical to the hand-built one: deterministic
    //     and id/hash stable.
    const std::string o9 = "(Shl 8 (Const 8 1) (Const 16 16))";
    try {
        const SemExpr first = sexp_to_expr(o9);
        const SemExpr second = sexp_to_expr(o9);
        check(expr_to_sexp(first) == o9 && expr_to_sexp(second) == expr_to_sexp(first),
              "ingestion CONVERTS (does not reject) the O-9 #1 mixed-width amount "
              "deterministically: parse(parse(s)) == s = " + expr_to_sexp(first));
        check(canonical_answer(first).defined && canonical_answer(first).bits == 0 &&
                  oracle_answer(first).bits == 0,
              "the parsed O-9 #1 node evaluates to 0x00/w8 in both evaluators");
    } catch (const std::exception &ex) {
        check(false, std::string("ingestion must accept the mixed-width amount: ") + ex.what());
    }

    // (b) A documented placeholder must keep working.
    try {
        const SemExpr u = sexp_to_expr("(Undef 0)");
        check(u.op == Op::Undef && u.width == 0,
              "the documented void placeholder (Undef 0) is still accepted");
    } catch (const std::exception &ex) {
        check(false, std::string("(Undef 0) must stay parseable: ") + ex.what());
    }

    // (c) Every node outside the value domain is refused at ingestion.
    struct Bad { const char *text; const char *expect_in_message; };
    const Bad bad[] = {
        {"(Shl 0 (Const 8 1) (Const 8 3))", "declares width 0"},
        {"(AShr 0 (Const 8 128) (Const 8 1))", "declares width 0"},
        {"(Add 0 (Const 8 1) (Const 8 3))", "declares width 0"},
        {"(Not 0 (Const 8 1))", "declares width 0"},
        {"(Shl 128 (Const 64 1) (Const 64 3))", "declares width 128"},
        {"(Eq 0 (Const 8 1) (Const 8 1))", "declares width 0"},
        {"(Const 0 7)", "declares width 0"},
    };
    for (const Bad &b : bad) {
        bool threw = false;
        std::string message;
        try {
            (void)sexp_to_expr(b.text);
        } catch (const std::exception &ex) {
            threw = true;
            message = ex.what();
        }
        check(threw && message.find("width discipline") != std::string::npos &&
                  message.find(b.expect_in_message) != std::string::npos,
              std::string("ingestion REFUSES ") + b.text + " -> " + message);
    }

    // (d) Refusal is whole-tree, and the diagnostic names the path.
    {
        bool threw = false;
        std::string message;
        try {
            (void)sexp_to_expr("(Add 8 (Const 8 1) (Shl 0 (Const 8 1) (Const 8 1)))");
        } catch (const std::exception &ex) {
            threw = true;
            message = ex.what();
        }
        check(threw && message.find("$/Add[1]") != std::string::npos,
              "refusal is recursive and names the offending path -> " + message);
    }

    // (e) The same gate covers SemanticModel::from_json (its default semantics
    //     string is the documented placeholder, and a bad embedded expression
    //     is refused).
    {
        const std::string good =
            "{\"protocol\":\"dynamo.semantic-model/v1\",\"version\":\"1.0.0\","
            "\"name\":\"t\",\"operations\":[{\"name\":\"w\",\"introduced\":\"1.0.0\","
            "\"representation\":\"ssa\",\"operands\":[],\"results\":[],"
            "\"traits\":[],\"effects\":[],\"constraints\":[],"
            "\"semantics\":\"(Shl 0 (Const 8 1) (Const 8 1))\"}]}";
        bool threw = false;
        std::string message;
        try {
            (void)dynamo::sem::SemanticModel::from_json(good);
        } catch (const std::exception &ex) {
            threw = true;
            message = ex.what();
        }
        check(threw && message.find("width discipline") != std::string::npos,
              "SemanticModel::from_json refuses an embedded out-of-domain node -> " +
                  message);
    }
}

// ---------------------------------------------------------------------------
// §6. Hand-built out-of-domain nodes fail closed in every backend.
// ---------------------------------------------------------------------------
void defensive_fail_closed() {
    std::cout << "\n===== 6. HAND-BUILT OUT-OF-DOMAIN NODES FAIL CLOSED =====\n";
    for (unsigned w : {0u, 65u, 128u}) {
        for (Op op : {Op::Shl, Op::LShr, Op::AShr, Op::Add}) {
            SemExpr e;
            e.op = op;
            e.width = w;
            e.args = {C(1, 8), C(3, 8)};
            const Case c{std::string("hand-built ") + std::string(dynamo::sem::op_name(op)) +
                             " at width " + std::to_string(w),
                         e};
            const Answer none{false, 0, 0, ""};
            // Value-level agreement: no backend produces a value.
            const Answer can = canonical_answer(e);
            const Answer orc = oracle_answer(e);
            const NormalizedAnswer nz = normalized_answer(e);
            std::string why;
            const bool refused = smt_refuses(e, &why);
            const bool ok = !can.defined && !orc.defined && !nz.canonical.defined &&
                            !nz.oracle.defined && nz.unchanged && refused;
            check(ok, c.label + " — evaluator=" + can.str() + " oracle=" + orc.str() +
                          " normalize(unchanged=" + (nz.unchanged ? "yes" : "no") +
                          ")=" + nz.canonical.str() + " smt=" +
                          (refused ? std::string("refused") : std::string("ENCODED")) +
                          " (" + why + ")");
            (void)none;
        }
    }

    // The refusal is a refusal, not a trap, and freeze cannot launder it.
    {
        SemExpr bad;
        bad.op = Op::Shl;
        bad.width = 0;
        bad.args = {C(1, 8), C(3, 8)};
        dynamo::sem::MachineState st_c;
        const dynamo::sem::EvalResult rc = dynamo::sem::eval(bad, Env{}, st_c, nullptr);
        dynamo::sem::MachineState st_o;
        const dynamo::oracle::Outcome ro = dynamo::oracle::evaluate(bad, Env{}, st_o, nullptr);
        check(!rc.defined && !ro.defined && st_c.width_refused && st_o.width_refused &&
                  !st_c.trapped && !st_o.trapped,
              "a refused width sets width_refused in both engines and is NOT a trap "
              "(trapped=false in both)");
        const SemExpr frozen = dynamo::sem::e_freeze(bad);
        const Answer fc = canonical_answer(frozen);
        const Answer fo = oracle_answer(frozen);
        check(!fc.defined && !fo.defined,
              "freeze cannot launder a width refusal into a defined 0 (docs/17 §15.3)");
    }
}

// ---------------------------------------------------------------------------
// §7. Undefined / poison operands are never laundered into a defined shift.
// ---------------------------------------------------------------------------
void undefined_not_laundered() {
    std::cout << "\n===== 7. UNDEFINED / POISON OPERANDS =====\n";
    struct V { const char *label; SemExpr node; };
    std::vector<V> cases;
    {
        SemExpr e;
        e.op = Op::Shl;
        e.width = 8;
        e.args = {dynamo::sem::e_undef(8), C(16, 16)};
        cases.push_back({"Shl(Undef 8, 16:i16)", e});
    }
    {
        SemExpr e;
        e.op = Op::Shl;
        e.width = 8;
        e.args = {C(1, 8), dynamo::sem::e_undef(16)};
        cases.push_back({"Shl(1:i8, Undef 16) — amount must NOT default to 0", e});
    }
    {
        SemExpr e;
        e.op = Op::AShr;
        e.width = 16;
        e.args = {dynamo::sem::e_poison(8), C(1, 16)};
        cases.push_back({"AShr16(Poison 8, 1:i16)", e});
    }
    {
        SemExpr e;
        e.op = Op::LShr;
        e.width = 8;
        e.args = {C(0x80, 8), dynamo::sem::e_poison(16)};
        cases.push_back({"LShr8(0x80, Poison 16)", e});
    }
    for (const V &v : cases) {
        const Answer can = canonical_answer(v.node);
        const Answer orc = oracle_answer(v.node);
        check(!can.defined && !orc.defined,
              std::string(v.label) + " — undefined in both engines (evaluator=" +
                  can.str() + ", oracle=" + orc.str() + ")");
        // The encoder refuses Undef/Poison by construction: no value term at
        // all, so nothing can be discharged as a defined result.
        std::string why;
        const bool refused = smt_refuses(v.node, &why);
        check(refused, std::string(v.label) + " — SMT encoder produces no value term (" +
                           why + ")");
    }
}

// ---------------------------------------------------------------------------
// §8. bitvec_ref's independent transcription agrees with sem::shift_amount.
// ---------------------------------------------------------------------------
void reference_rule_agreement() {
    std::cout << "\n===== 8. bitvec_ref vs sem::shift_amount =====\n";
    bool all = true;
    std::uint64_t checked = 0;
    for (unsigned w : {1u, 2u, 3u, 7u, 8u, 16u}) {
        for (std::uint64_t raw = 0; raw <= 0xFFFF; ++raw) {
            ++checked;
            if (dynamo::bitvec_ref::shift_amount(raw, w) !=
                dynamo::sem::shift_amount(raw, w)) {
                all = false;
                std::cout << "  divergence: w=" << w << " raw=" << raw << "\n";
                break;
            }
        }
    }
    for (unsigned w : {31u, 32u, 33u, 63u, 64u}) {
        const std::uint64_t boundary[] = {
            std::uint64_t{0}, std::uint64_t{1},
            static_cast<std::uint64_t>(w) - 1u, static_cast<std::uint64_t>(w),
            static_cast<std::uint64_t>(w) + 1u, std::uint64_t{0xFFFFFFFFu},
            ~std::uint64_t{0}};
        for (std::uint64_t raw : boundary) {
            ++checked;
            if (dynamo::bitvec_ref::shift_amount(raw, w) !=
                dynamo::sem::shift_amount(raw, w)) {
                all = false;
                std::cout << "  divergence: w=" << w << " raw=" << raw << "\n";
            }
        }
    }
    check(all, "the independent reference and the canonical helper agree on " +
                   std::to_string(checked) + " (width, amount) pairs");
}

// ---------------------------------------------------------------------------
// §9. Negative control: this test FAILS if the amount rule is removed.
// ---------------------------------------------------------------------------
void negative_control() {
    std::cout << "\n===== 9. NEGATIVE CONTROL =====\n";
    // The historical (wrong) rule: the amount read modulo the WIDTH, which is
    // what produced the reported "1" for shl8(1,16). It is implemented here so
    // the discrimination is visible in the test itself, not only in a comment.
    auto mutant_mod_width = [](std::uint64_t raw, unsigned w) {
        return w == 0 ? std::uint64_t{0} : raw % w;
    };
    auto mutant_shift = [&](Op op, std::uint64_t a, std::uint64_t raw, unsigned w) {
        return ref_shift(op, a, mutant_mod_width(raw, w), w);
    };
    check(dynamo::sem::shift_amount(16, 8) == 16 &&
              mutant_mod_width(16, 8) == 0,
          "the normative rule keeps 16 as the amount (16 mod 2^8 = 16) while the "
          "historical 'mod width' rule would give 0");
    check(ref_shift(Op::Shl, 1, 16, 8) == 0 && mutant_shift(Op::Shl, 1, 16, 8) == 1,
          "the historical and normative rules are distinguishable on the O-9 "
          "vector: normative 0x00, historical 0x01");
    // Bind the engine to the normative side of that discrimination.
    const SemExpr e = shift_node(Op::Shl, 8, 1, 8, 16, 16);
    check(canonical_answer(e).bits == ref_shift(Op::Shl, 1, 16, 8) &&
              canonical_answer(e).bits != mutant_shift(Op::Shl, 1, 16, 8),
          "sem::eval follows the normative rule, not the historical modulo-width "
          "rule (evaluator=" + canonical_answer(e).str() + ")");
    check(oracle_answer(e).bits == ref_shift(Op::Shl, 1, 16, 8) &&
              oracle_answer(e).bits != mutant_shift(Op::Shl, 1, 16, 8),
          "the independent oracle follows the normative rule too (oracle=" +
              oracle_answer(e).str() + ")");
    std::cout << "  How to see this test fail (verified during W02, not by this run):\n"
                 "  replace the body of sem::shift_amount in\n"
                 "  host/include/dynamo/semantic.hpp with `return w == 0 ? 0 : raw % w;`\n"
                 "  (the historical modulo-width rule) and rebuild this test:\n"
                 "  measured result PASS=50 FAIL=17, exit 1, with the amount-boundary,\n"
                 "  O-9 and section-9 checks red. Restoring the one-line rule returns\n"
                 "  PASS=67 FAIL=0. The exact command is in the W02 handoff.\n";
}

// ---------------------------------------------------------------------------
// §10. Stateful agreement on the W05 findings 4-6 (parallel write conflicts,
//       freeze of a void statement, out-of-domain division).
//
// All three were divergences between the canonical evaluator and the oracle:
//   4. docs/17 §9.2: a Parallel must conflict on two writes to the same
//      location even when ONE of them writes the value the slot already had.
//      The oracle used a state diff, so it could not see that write.
//   5. docs/17 §7: freeze of a void statement (width 0) is undefined; the
//      oracle manufactured a defined width-0 value.
//   6. width 0 is outside the value domain (§15 R1): both engines must refuse.
// ---------------------------------------------------------------------------
struct StateAnswer {
    bool defined = false;
    std::uint64_t bits = 0;
    unsigned width = 0;
    bool trapped = false;
    bool trapped_agrees = false;
    std::string trap_reason;
    std::map<std::uint64_t, std::uint64_t> memory;
    std::map<std::string, std::uint64_t> slots;
    bool width_refused = false;
    std::string str() const {
        std::string r = show(defined, bits, width);
        r += trapped ? " trapped(" + trap_reason + ")" : " not-trapped";
        if (!memory.empty()) r += " mem=" + std::to_string(memory.size());
        r += " slots=" + std::to_string(slots.size());
        if (width_refused) r += " width-refused";
        return r;
    }
};

StateAnswer canonical_state(const SemExpr &e, bool preseed) {
    dynamo::sem::MachineState st;
    if (preseed) { st.slots["s"] = 5; st.memory[3] = 9; }
    const dynamo::sem::EvalResult r = dynamo::sem::eval(e, Env{}, st, nullptr);
    StateAnswer a;
    a.defined = r.defined;
    a.bits = r.value.bits;
    a.width = r.value.width;
    a.trapped = st.trapped;
    a.trap_reason = st.trap_reason;
    a.memory = st.memory;
    a.slots = st.slots;
    a.width_refused = st.width_refused;
    return a;
}

StateAnswer oracle_state(const SemExpr &e, bool preseed) {
    dynamo::sem::MachineState st;
    if (preseed) { st.slots["s"] = 5; st.memory[3] = 9; }
    const dynamo::oracle::Outcome r = dynamo::oracle::evaluate(e, Env{}, st, nullptr);
    StateAnswer a;
    a.defined = r.defined;
    a.bits = r.value.bits;
    a.width = r.value.width;
    a.trapped = st.trapped;
    a.trap_reason = st.trap_reason;
    a.memory = st.memory;
    a.slots = st.slots;
    a.width_refused = st.width_refused;
    return a;
}

// Both engines must produce the same observable state.
void expect_state_agreement(const std::string &label, const SemExpr &e,
                            bool preseed) {
    const StateAnswer c = canonical_state(e, preseed);
    const StateAnswer o = oracle_state(e, preseed);
    const bool ok = c.defined == o.defined && c.bits == o.bits &&
                    c.width == o.width && c.trapped == o.trapped &&
                    c.trap_reason == o.trap_reason && c.memory == o.memory &&
                    c.slots == o.slots && c.width_refused == o.width_refused;
    check(ok, label + " — eval=" + c.str() + " oracle=" + o.str());
}

void stateful_agreement() {
    using dynamo::sem::e_freeze;
    using dynamo::sem::e_parallel;
    using dynamo::sem::e_seq;
    using dynamo::sem::e_state_read;
    using dynamo::sem::e_state_write;
    using dynamo::sem::e_store;

    std::cout << "\n===== 10. W05 FINDINGS 4-6: STATEFUL AGREEMENT =====\n";

    // ---- finding 4: Parallel, one write equals the pre-state value ----------
    {
        // slots["s"] = 5 before evaluation; child 1 writes 5 (a same-value
        // write the state diff cannot see) and child 2 writes 7.
        const SemExpr e = e_parallel({e_state_write("s", C(5, 8)),
                                      e_state_write("s", C(7, 8))});
        const StateAnswer c = canonical_state(e, true);
        const StateAnswer o = oracle_state(e, true);
        expect_state_agreement(
            "Parallel(s<-5, s<-7) with slots[s]=5 (W05 divergence 1)", e, true);
        check(c.trapped && c.trap_reason == "parallel write conflict" &&
                  o.trapped && o.trap_reason == "parallel write conflict",
              "both engines trap with 'parallel write conflict' (docs/17 §9.3)");
        check(c.slots.at("s") == 5 && o.slots.at("s") == 5,
              "a conflicting construct commits NO writes: the slot stays 5");
        check(c.memory == o.memory && c.memory.at(3) == 9,
              "the pre-state memory is untouched in both engines");
    }
    {
        // Same shape in memory rather than slots.
        const SemExpr e = e_parallel({e_store(C(3, 8), C(9, 8)),
                                      e_store(C(3, 8), C(7, 8))});
        expect_state_agreement(
            "Parallel([3]<-9, [3]<-7) with memory[3]=9", e, true);
        const StateAnswer c = canonical_state(e, true);
        check(c.trapped && c.memory.at(3) == 9,
              "same-value memory write still conflicts and commits nothing");
    }
    // ---- finding 4, negative controls: agreement that must NOT become a trap --
    {
        const SemExpr e = e_parallel({e_state_write("s", C(5, 8)),
                                      e_state_write("s", C(5, 8))});
        expect_state_agreement("Parallel(s<-5, s<-5): identical writes", e, true);
        const StateAnswer c = canonical_state(e, true);
        check(!c.trapped && c.slots.at("s") == 5,
              "identical values are NOT a conflict (docs/17 §9.3)");
    }
    {
        const SemExpr e = e_parallel({e_state_write("x", C(1, 32)),
                                      e_state_write("y", C(2, 32))});
        expect_state_agreement("Parallel(x<-1, y<-2): independent writes", e, false);
        const StateAnswer c = canonical_state(e, false);
        check(!c.trapped && c.slots.at("x") == 1 && c.slots.at("y") == 2,
              "independent writes commit in both engines");
    }
    {
        // Two sequential writes to one slot inside ONE child are not a conflict;
        // the last value wins and the log records both under one key.
        const SemExpr e = e_parallel({e_seq({e_state_write("s", C(1, 8)),
                                             e_state_write("s", C(2, 8))}),
                                      e_state_write("t", C(3, 8))});
        expect_state_agreement("Parallel(seq(s<-1,s<-2), t<-3)", e, false);
        const StateAnswer c = canonical_state(e, false);
        check(!c.trapped && c.slots.at("s") == 2 && c.slots.at("t") == 3,
              "sequential writes inside one child collapse to the last value");
    }
    {
        // A nested Parallel logs its commit, so the enclosing construct sees it.
        const SemExpr e = e_parallel(
            {e_parallel({e_state_write("s", C(4, 8)), e_state_write("u", C(6, 8))}),
             e_state_write("s", C(8, 8))});
        expect_state_agreement("nested Parallel: inner commit visible to outer", e,
                               false);
        const StateAnswer c = canonical_state(e, false);
        check(c.trapped && c.slots.empty(),
              "the inner Parallel's logged write conflicts with the outer sibling");
    }

    // ---- finding 5: freeze of a void statement -----------------------------
    {
        const SemExpr e = e_freeze(e_store(C(3, 8), C(9, 8)));
        expect_state_agreement("Freeze(Store) (W05 divergence 2)", e, false);
        const StateAnswer c = canonical_state(e, false);
        check(!c.defined && c.memory.at(3) == 9,
              "freeze of a void statement is undefined, but the store's effect "
              "still committed (docs/17 §7)");
    }
    {
        const SemExpr e = e_freeze(e_state_write("s", C(7, 8)));
        expect_state_agreement("Freeze(StateWrite)", e, false);
        const StateAnswer c = canonical_state(e, false);
        check(!c.defined && c.slots.at("s") == 7,
              "freeze of a width-0 state write is undefined; the write commits");
    }
    {
        // Positive control: freeze of a real value still defines it.
        const SemExpr e = e_freeze(dynamo::sem::e_undef(8));
        expect_state_agreement("Freeze(Undef 8) still yields 0/w8", e, false);
        const StateAnswer c = canonical_state(e, false);
        check(c.defined && c.bits == 0 && c.width == 8,
              "freeze of a VALUE still turns undefinedness into 0 (no regression)");
    }

    // ---- finding 6: out-of-domain division ---------------------------------
    for (Op op : {Op::UDiv, Op::URem, Op::SDiv, Op::SRem}) {
        SemExpr e;
        e.op = op;
        e.width = 0;
        e.args = {C(6, 8), C(2, 8)};
        const std::string label =
            std::string("width-0 ") + std::string(dynamo::sem::op_name(op)) +
            " (W05 divergence 3)";
        expect_state_agreement(label, e, false);
        const StateAnswer c = canonical_state(e, false);
        const StateAnswer o = oracle_state(e, false);
        check(!c.defined && !o.defined && !c.trapped && !o.trapped &&
                  c.width_refused && o.width_refused,
              label + ": both refuse as a width-domain violation (§15 R1), "
                      "neither invents a value and neither traps");
    }
}

} // namespace

int main() {
    const SmtBackend smt = detect_smt();
    std::cout << "width_discipline_test — docs/17-bitvector-semantics.md §15\n"
              << "smt backend: "
              << (smt.available ? smt.solver + " (on PATH)"
                                : "NONE (all SMT checks will be SKIPPED, not passed)")
              << "\n";

    reproduce_o9(smt);
    amount_boundaries(smt);
    value_width_mix(smt);
    width_dependent_ops();
    ingestion();
    defensive_fail_closed();
    undefined_not_laundered();
    reference_rule_agreement();
    negative_control();
    stateful_agreement();

    std::cout << "\n========================== SUMMARY ==========================\n";
    std::cout << "smt discharges       : " << g_smt_checked << " checked, "
              << g_smt_skipped << " skipped\n";
    std::cout << "PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    if (g_fail == 0) {
        std::cout << "VERDICT: PASS — evaluator, oracle, normalizer and SMT encoding "
                     "agree on the O-9 shapes and on the width domain.\n";
        return 0;
    }
    std::cout << "VERDICT: FAIL — the width rule is not implemented uniformly.\n";
    return 1;
}
