// ===========================================================================
// semantic_vectors_test.cpp — normative regression vectors (A00, corrective;
// extended by W01 with the exhaustive docs/17 §11-§13 conformance suite).
//
// Locks the corrected canonical semantics in docs/17-bitvector-semantics.md.
// Covers the explicitly required vectors (instructions 83-85): eq_i32(2,4),
// signed comparisons, sext_i8_to_i16(-1), shifts at operand-width boundaries,
// parallel independent/conflicting writes, trapped children, exhausted shared
// budgets, and undefinedness/conversion/division behaviour.
//
// W01 additions (see the block after the helpers):
//   A  exhaustive widths 1-8: every operand pair for 13 binary ops + 10
//      comparisons, both unary ops and every 1..4 -> 1..4 conversion, comparing
//      dynamo::sem::eval against the independent dynamo::bitvec_ref;
//   B  the literal cells of the normative tables docs/17 §11.1/§11.2, checked
//      against BOTH engines (a coordinated bug cannot hide);
//   C  the §12 boundary sets at widths 8/16/32/64 plus a fixed-seed sweep;
//   D  the boundary cross-product for every remaining width 9-63;
//   E  the §13 mixed-width tie-break and named §4/§5/§6/§12 vectors.
//
// Standalone build (one line):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/semantic_vectors_test.cpp -o /tmp/semantic_vectors_test
// ===========================================================================
#include <dynamo/semantic.hpp>
#include <dynamo/bitvec_ref.hpp>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace dynamo::sem;

static int PASS = 0, FAIL = 0;
static void ck(bool c, const std::string &m) {
    if (c) { ++PASS; std::cout << "[PASS] " << m << "\n"; }
    else   { ++FAIL; std::cout << "[FAIL] " << m << "\n"; }
}
// Evaluate with a fresh state; return the bits (or 0 if undefined).
static std::uint64_t sh(const SemExpr &e,
                        std::map<std::string, Value> env = {}) {
    MachineState st;
    return eval(e, env, st).value.bits;
}
static bool isundef(const SemExpr &e) {
    MachineState st;
    return !eval(e, {}, st).defined;
}
static SemExpr C(long long v, unsigned w) { return e_const(v, w); }
static SemExpr V(const char *n, unsigned w) { return e_var(n, w); }

// ---------------------------------------------------------------------------
// W01 independent cross-check: docs/17 §11-§14.
//
// `dynamo::bitvec_ref` is a separate implementation derived from the SPEC text
// (it does not include semantic.hpp and shares no code with sem::eval). Below,
// `sem::eval` must agree with it on:
//   A. every operand pair at widths 1-4 (23 binary ops + 2 unary ops + every
//      src/dst conversion with 1 <= src,dst <= 4);
//   B. the literal cells of the normative tables docs/17 §11.1/§11.2;
//   C. the §12 boundary sets at widths 8/16/32/64 plus a fixed-seed sweep;
//   D. the §13 mixed-width tie-break.
// The literal tables `kDocTbl*` are transcribed from docs/17, so a coordinated
// change to *both* engines cannot hide behind their agreement.
//
// A mismatch below is a DEFECT REPORT. Expected values are never adjusted to
// match the evaluator.
// ---------------------------------------------------------------------------
static constexpr unsigned char kTrapCell = 0xFFu; // trap sentinel in kDocTbl*

// docs/17 §11.1 — width 1, exhaustive. Index i < 13 is a binary op in kW01Bin
// order, i >= 13 is a comparison in kW01Cmp order; each row is [a][b] flattened.
static const unsigned char kDocTbl1[23][4] = {
    {0, 1, 1, 0}, // add
    {0, 1, 1, 0}, // sub
    {0, 0, 0, 1}, // mul
    {0, 0, 0, 1}, // and
    {0, 1, 1, 1}, // or
    {0, 1, 1, 0}, // xor
    {0, 0, 1, 0}, // shl
    {0, 0, 1, 0}, // lshr
    {0, 0, 1, 1}, // ashr
    {kTrapCell, 0, kTrapCell, 1}, // udiv
    {kTrapCell, 0, kTrapCell, 0}, // urem
    {kTrapCell, 0, kTrapCell, 1}, // sdiv
    {kTrapCell, 0, kTrapCell, 0}, // srem
    {1, 0, 0, 1}, // eq
    {0, 1, 1, 0}, // ne
    {0, 1, 0, 0}, // ult
    {1, 1, 0, 1}, // ule
    {0, 0, 1, 0}, // ugt
    {1, 0, 1, 1}, // uge
    {0, 0, 1, 0}, // slt
    {1, 0, 1, 1}, // sle
    {0, 1, 0, 0}, // sgt
    {1, 1, 0, 1}, // sge
};
static const unsigned char kDocUn1_not[2] = {1, 0};
static const unsigned char kDocUn1_neg[2] = {0, 1};

// docs/17 §11.2 — width 2, exhaustive; same row order.
static const unsigned char kDocTbl2[23][16] = {
    {0, 1, 2, 3, 1, 2, 3, 0, 2, 3, 0, 1, 3, 0, 1, 2}, // add
    {0, 3, 2, 1, 1, 0, 3, 2, 2, 1, 0, 3, 3, 2, 1, 0}, // sub
    {0, 0, 0, 0, 0, 1, 2, 3, 0, 2, 0, 2, 0, 3, 2, 1}, // mul
    {0, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0, 1, 2, 3}, // and
    {0, 1, 2, 3, 1, 1, 3, 3, 2, 3, 2, 3, 3, 3, 3, 3}, // or
    {0, 1, 2, 3, 1, 0, 3, 2, 2, 3, 0, 1, 3, 2, 1, 0}, // xor
    {0, 0, 0, 0, 1, 2, 0, 0, 2, 0, 0, 0, 3, 2, 0, 0}, // shl
    {0, 0, 0, 0, 1, 0, 0, 0, 2, 1, 0, 0, 3, 1, 0, 0}, // lshr
    {0, 0, 0, 0, 1, 0, 0, 0, 2, 3, 3, 3, 3, 3, 3, 3}, // ashr
    {kTrapCell, 0, 0, 0, kTrapCell, 1, 0, 0, kTrapCell, 2, 1, 0, kTrapCell, 3, 1, 1}, // udiv
    {kTrapCell, 0, 0, 0, kTrapCell, 0, 1, 1, kTrapCell, 0, 0, 2, kTrapCell, 0, 1, 0}, // urem
    {kTrapCell, 0, 0, 0, kTrapCell, 1, 0, 3, kTrapCell, 2, 1, 2, kTrapCell, 3, 0, 1}, // sdiv
    {kTrapCell, 0, 0, 0, kTrapCell, 0, 1, 0, kTrapCell, 0, 0, 0, kTrapCell, 0, 3, 0}, // srem
    {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, // eq
    {0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0}, // ne
    {0, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0}, // ult
    {1, 1, 1, 1, 0, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0, 1}, // ule
    {0, 0, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0}, // ugt
    {1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 1, 1, 1, 1}, // uge
    {0, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0}, // slt
    {1, 1, 0, 0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0, 1}, // sle
    {0, 0, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0}, // sgt
    {1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1}, // sge
};
static const unsigned char kDocUn2_not[4] = {3, 2, 1, 0};
static const unsigned char kDocUn2_neg[4] = {0, 3, 2, 1};

static const Op kW01Bin[] = {Op::Add, Op::Sub, Op::Mul, Op::And, Op::Or,
                             Op::Xor, Op::Shl, Op::LShr, Op::AShr, Op::UDiv,
                             Op::URem, Op::SDiv, Op::SRem};
static const char *kW01BinName[] = {"add", "sub", "mul", "and", "or", "xor",
                                    "shl", "lshr", "ashr", "udiv", "urem",
                                    "sdiv", "srem"};
static const Op kW01Cmp[] = {Op::Eq, Op::Ne, Op::ULT, Op::ULE, Op::UGT, Op::UGE,
                             Op::SLT, Op::SLE, Op::SGT, Op::SGE};
static const char *kW01CmpName[] = {"eq", "ne", "ult", "ule", "ugt", "uge",
                                    "slt", "sle", "sgt", "sge"};

// Bit-preserving uint64 -> literal conversion for e_const (no
// implementation-defined narrowing); eval() converts the literal back exactly.
static long long w01_imm(std::uint64_t v) {
    long long r;
    std::memcpy(&r, &v, sizeof r);
    return r;
}
static std::string w01_hex(std::uint64_t v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "0x%llX", (unsigned long long)v);
    return buf;
}
// The reference result for one binary/comparison node; nullopt == normative trap.
static std::optional<std::uint64_t> w01_ref(Op op, std::uint64_t a,
                                            std::uint64_t b, unsigned w) {
    using namespace dynamo::bitvec_ref;
    switch (op) {
    case Op::Add: return add(a, b, w);
    case Op::Sub: return sub(a, b, w);
    case Op::Mul: return mul(a, b, w);
    case Op::And: return bit_and(a, b, w);
    case Op::Or: return bit_or(a, b, w);
    case Op::Xor: return bit_xor(a, b, w);
    case Op::Shl: return shl(a, b, w);
    case Op::LShr: return lshr(a, b, w);
    case Op::AShr: return ashr(a, b, w);
    case Op::UDiv: return udiv(a, b, w);
    case Op::URem: return urem(a, b, w);
    case Op::SDiv: return sdiv(a, b, w);
    case Op::SRem: return srem(a, b, w);
    case Op::Eq: return eq(a, b, w);
    case Op::Ne: return ne(a, b, w);
    case Op::ULT: return ult(a, b, w);
    case Op::ULE: return ule(a, b, w);
    case Op::UGT: return ugt(a, b, w);
    case Op::UGE: return uge(a, b, w);
    case Op::SLT: return slt(a, b, w);
    case Op::SLE: return sle(a, b, w);
    case Op::SGT: return sgt(a, b, w);
    case Op::SGE: return sge(a, b, w);
    default: return std::nullopt;
    }
}
// Compare one evaluator result against the reference; returns true on agreement
// and appends a human-readable diagnosis to `why` on mismatch.
static bool w01_agree(const EvalResult &got, const MachineState &st,
                      const std::optional<std::uint64_t> &want, unsigned w,
                      std::string &why, const std::string &what) {
    if (!want) { // normative trap
        if (got.defined || !st.trapped) {
            why = what + ": expected trap, eval defined=" +
                  (got.defined ? "1" : "0") + " trapped=" + (st.trapped ? "1" : "0");
            return false;
        }
        return true;
    }
    if (!got.defined) { why = what + ": expected " + w01_hex(*want) + ", eval undefined"; return false; }
    if (got.value.bits != *want || got.value.width != w) {
        why = what + ": expected " + w01_hex(*want) + " @" + std::to_string(w) +
              ", eval " + w01_hex(got.value.bits) + " @" + std::to_string(got.value.width);
        return false;
    }
    return true;
}
// Boundary operand set for widths 8/16/32/64 (docs/17 §12).
static std::vector<std::uint64_t> w01_edge_values(unsigned w) {
    const std::uint64_t m = dynamo::bitvec_ref::mask(w);
    const std::uint64_t sign = std::uint64_t{1} << (w - 1);
    const std::uint64_t raw[] = {
        0, 1, 2, 3,
        static_cast<std::uint64_t>(w - 2), static_cast<std::uint64_t>(w - 1),
        static_cast<std::uint64_t>(w), static_cast<std::uint64_t>(w + 1),
        m, m - 1, sign, sign - 1, sign + 1,
        m / 3, m / 5, std::uint64_t{7},
        m & 0x5555555555555555ULL, m & 0xAAAAAAAAAAAAAAAAULL,
    };
    std::vector<std::uint64_t> v;
    for (std::uint64_t x : raw) v.push_back(x & m);
    return v;
}

// A. Exhaustive widths 1-8: every operator, every operand pair, both engines.
static void w01_check_exhaustive_widths() {
    for (unsigned w = 1; w <= 8; ++w) {
        const std::uint64_t n = std::uint64_t{1} << w;
        std::uint64_t cases = 0, bad = 0;
        std::string first;
        for (std::size_t i = 0; i < std::size(kW01Bin); ++i) {
            for (std::uint64_t a = 0; a < n; ++a) {
                for (std::uint64_t b = 0; b < n; ++b) {
                    const Op op = kW01Bin[i];
                    MachineState st;
                    const EvalResult got =
                        eval(e_bin(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                             {}, st);
                    std::string why;
                    ++cases;
                    if (!w01_agree(got, st, w01_ref(op, a, b, w), w, why,
                                   std::string(kW01BinName[i]) + "(" + w01_hex(a) + "," +
                                       w01_hex(b) + ")@w" + std::to_string(w))) {
                        ++bad;
                        if (first.empty()) first = why;
                    }
                }
            }
        }
        for (std::size_t i = 0; i < std::size(kW01Cmp); ++i) {
            for (std::uint64_t a = 0; a < n; ++a) {
                for (std::uint64_t b = 0; b < n; ++b) {
                    const Op op = kW01Cmp[i];
                    MachineState st;
                    const EvalResult got =
                        eval(e_cmp(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                             {}, st);
                    std::string why;
                    ++cases;
                    if (!w01_agree(got, st, w01_ref(op, a, b, w), 1, why,
                                   std::string(kW01CmpName[i]) + "(" + w01_hex(a) + "," +
                                       w01_hex(b) + ")@w" + std::to_string(w))) {
                        ++bad;
                        if (first.empty()) first = why;
                    }
                }
            }
        }
        for (Op op : {Op::Not, Op::Neg}) {
            for (std::uint64_t a = 0; a < n; ++a) {
                MachineState st;
                const EvalResult got = eval(e_unary(op, e_const(w01_imm(a), w)), {}, st);
                const std::uint64_t want = (op == Op::Not)
                    ? dynamo::bitvec_ref::bit_not(a, w)
                    : dynamo::bitvec_ref::neg(a, w);
                std::string why;
                ++cases;
                if (!w01_agree(got, st, want, w, why,
                               std::string(op == Op::Not ? "not" : "neg") + "(" +
                                   w01_hex(a) + ")@w" + std::to_string(w))) {
                    ++bad;
                    if (first.empty()) first = why;
                }
            }
        }
        for (unsigned sw = 1; sw <= 4; ++sw) {
            for (unsigned dw = 1; dw <= 4; ++dw) {
                for (std::uint64_t a = 0; a < (std::uint64_t{1} << sw); ++a) {
                    const std::uint64_t want[4] = {
                        dynamo::bitvec_ref::zext(a, sw, dw),
                        dynamo::bitvec_ref::sext(a, sw, dw),
                        dynamo::bitvec_ref::trunc(a, sw, dw),
                        dynamo::bitvec_ref::bitcast(a, sw, dw)};
                    const Op ops[4] = {Op::Zext, Op::Sext, Op::Trunc, Op::Bitcast};
                    for (int k = 0; k < 4; ++k) {
                        MachineState st;
                        const EvalResult got =
                            eval(e_conv(ops[k], dw, e_const(w01_imm(a), sw)), {}, st);
                        std::string why;
                        ++cases;
                        if (!w01_agree(got, st, want[k], dw, why,
                                       std::string(op_name(ops[k])) + "(" + w01_hex(a) +
                                           ") " + std::to_string(sw) + "->" +
                                           std::to_string(dw))) {
                            ++bad;
                            if (first.empty()) first = why;
                        }
                    }
                }
            }
        }
        ck(bad == 0, "A: exhaustive w=" + std::to_string(w) + " eval==ref (" +
                         std::to_string(cases) + " cases)" +
                         (bad ? " [" + std::to_string(bad) + " bad, first: " + first + "]" : ""));
    }
}

// B. Literal cells of docs/17 §11.1 (w=1) and §11.2 (w=2): both engines must
// equal the table, not merely each other.
static void w01_check_doc_table(unsigned w, const unsigned char *tbl,
                                const unsigned char *un_not,
                                const unsigned char *un_neg) {
    const unsigned n = 1u << w;
    std::uint64_t cases = 0, bad = 0;
    std::string first;
    for (std::size_t i = 0; i < 23; ++i) {
        const bool cmp = i >= 13;
        const Op op = cmp ? kW01Cmp[i - 13] : kW01Bin[i];
        for (unsigned a = 0; a < n; ++a) {
            for (unsigned b = 0; b < n; ++b) {
                const unsigned char cell = tbl[i * n * n + a * n + b];
                const bool trap = cell == kTrapCell;
                MachineState st;
                const EvalResult got = cmp
                    ? eval(e_cmp(op, e_const(a, w), e_const(b, w)), {}, st)
                    : eval(e_bin(op, e_const(a, w), e_const(b, w)), {}, st);
                ++cases;
                const char *nm = cmp ? kW01CmpName[i - 13] : kW01BinName[i];
                bool ok;
                std::string why;
                if (trap) {
                    ok = !got.defined && st.trapped;
                    why = std::string(nm) + "(" + w01_hex(a) + "," + w01_hex(b) +
                          ")@w" + std::to_string(w) + ": doc says trap";
                } else {
                    const unsigned rw = cmp ? 1u : w;
                    ok = got.defined && got.value.bits == cell && got.value.width == rw;
                    why = std::string(nm) + "(" + w01_hex(a) + "," + w01_hex(b) +
                          ")@w" + std::to_string(w) + ": doc says " +
                          w01_hex(cell) + ", eval " +
                          (got.defined ? w01_hex(got.value.bits) : std::string("undefined"));
                }
                if (!ok) { ++bad; if (first.empty()) first = why; }
                // and the reference must equal the table too
                const std::optional<std::uint64_t> ref = w01_ref(op, a, b, w);
                ++cases;
                if (trap ? ref.has_value() : (!ref || *ref != cell)) {
                    ++bad;
                    if (first.empty())
                        first = std::string(nm) + ": reference disagrees with doc §11";
                }
            }
        }
    }
    for (unsigned a = 0; a < n; ++a) {
        for (int k = 0; k < 2; ++k) {
            const Op op = k == 0 ? Op::Not : Op::Neg;
            const unsigned char cell = k == 0 ? un_not[a] : un_neg[a];
            MachineState st;
            const EvalResult got = eval(e_unary(op, e_const(a, w)), {}, st);
            ++cases;
            if (!got.defined || got.value.bits != cell || got.value.width != w) {
                ++bad;
                if (first.empty())
                    first = std::string(k == 0 ? "not" : "neg") + "(" + w01_hex(a) +
                            ")@w" + std::to_string(w) + ": doc says " + w01_hex(cell);
            }
            const std::uint64_t ref = k == 0 ? dynamo::bitvec_ref::bit_not(a, w)
                                             : dynamo::bitvec_ref::neg(a, w);
            ++cases;
            if (ref != cell) {
                ++bad;
                if (first.empty()) first = "reference disagrees with doc unary table";
            }
        }
    }
    ck(bad == 0, "B: literal docs/17 §11." + std::to_string(w) +
                     " table cells x2 engines (" + std::to_string(cases) + " checks)" +
                     (bad ? " [" + std::to_string(bad) + " bad, first: " + first + "]" : ""));
}

// Cross-check all 13 binary, 10 comparison and 2 unary operators on one operand
// set at width `w` against the reference. Accumulates case/error counts.
static void w01_crosscheck_ops(unsigned w, const std::vector<std::uint64_t> &vals,
                               std::uint64_t &cases, std::uint64_t &bad,
                               std::string &first) {
    for (std::size_t i = 0; i < std::size(kW01Bin); ++i) {
        for (std::uint64_t a : vals) {
            for (std::uint64_t b : vals) {
                const Op op = kW01Bin[i];
                MachineState st;
                const EvalResult got =
                    eval(e_bin(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                         {}, st);
                std::string why;
                ++cases;
                if (!w01_agree(got, st, w01_ref(op, a, b, w), w, why,
                               std::string(kW01BinName[i]) + "(" + w01_hex(a) + "," +
                                   w01_hex(b) + ")@w" + std::to_string(w))) {
                    ++bad;
                    if (first.empty()) first = why;
                }
            }
        }
    }
    for (std::size_t i = 0; i < std::size(kW01Cmp); ++i) {
        for (std::uint64_t a : vals) {
            for (std::uint64_t b : vals) {
                const Op op = kW01Cmp[i];
                MachineState st;
                const EvalResult got =
                    eval(e_cmp(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                         {}, st);
                std::string why;
                ++cases;
                if (!w01_agree(got, st, w01_ref(op, a, b, w), 1, why,
                               std::string(kW01CmpName[i]) + "(" + w01_hex(a) + "," +
                                   w01_hex(b) + ")@w" + std::to_string(w))) {
                    ++bad;
                    if (first.empty()) first = why;
                }
            }
        }
    }
    for (std::uint64_t a : vals) {
        for (Op op : {Op::Not, Op::Neg}) {
            MachineState st;
            const EvalResult got = eval(e_unary(op, e_const(w01_imm(a), w)), {}, st);
            const std::uint64_t want = op == Op::Not
                ? dynamo::bitvec_ref::bit_not(a, w)
                : dynamo::bitvec_ref::neg(a, w);
            std::string why;
            ++cases;
            if (!w01_agree(got, st, want, w, why,
                           std::string(op == Op::Not ? "not" : "neg") + "(" +
                               w01_hex(a) + ")@w" + std::to_string(w))) {
                ++bad;
                if (first.empty()) first = why;
            }
        }
    }
}

// C. §12 boundary sets at widths 8/16/32/64 (sign, wrap, saturating shifts,
// min/-1 division, conversions) cross-checked against the reference.
static void w01_check_edge_widths() {
    for (unsigned w : {8u, 16u, 32u, 64u}) {
        const std::vector<std::uint64_t> vals = w01_edge_values(w);
        std::uint64_t cases = 0, bad = 0;
        std::string first;
        w01_crosscheck_ops(w, vals, cases, bad, first);
        for (std::uint64_t a : vals) {
            for (unsigned dw : {8u, 16u, 32u, 64u}) {
                const std::uint64_t want[4] = {
                    dynamo::bitvec_ref::zext(a, w, dw),
                    dynamo::bitvec_ref::sext(a, w, dw),
                    dynamo::bitvec_ref::trunc(a, w, dw),
                    dynamo::bitvec_ref::bitcast(a, w, dw)};
                const Op ops[4] = {Op::Zext, Op::Sext, Op::Trunc, Op::Bitcast};
                for (int k = 0; k < 4; ++k) {
                    MachineState st;
                    const EvalResult got =
                        eval(e_conv(ops[k], dw, e_const(w01_imm(a), w)), {}, st);
                    std::string why;
                    ++cases;
                    if (!w01_agree(got, st, want[k], dw, why,
                                   std::string(op_name(ops[k])) + "(" + w01_hex(a) + ") " +
                                       std::to_string(w) + "->" + std::to_string(dw))) {
                        ++bad;
                        if (first.empty()) first = why;
                    }
                }
            }
        }
        ck(bad == 0, "C: §12 boundary set w=" + std::to_string(w) + " eval==ref (" +
                         std::to_string(cases) + " cases)" +
                         (bad ? " [" + std::to_string(bad) + " bad, first: " + first + "]" : ""));
    }
}

// C'. Fixed-seed sweep over the full width-8/16/32/64 domains (deterministic).
static void w01_check_edge_sweep() {
    for (unsigned w : {8u, 16u, 32u, 64u}) {
        std::uint64_t seed = 0x9E3779B97F4A7C15ULL ^ w;
        auto next = [&seed]() {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return seed;
        };
        const std::uint64_t m = dynamo::bitvec_ref::mask(w);
        std::uint64_t cases = 0, bad = 0;
        std::string first;
        for (int k = 0; k < 1000; ++k) {
            const std::uint64_t a = next() & m;
            const std::uint64_t b = next() & m;
            for (std::size_t i = 0; i < std::size(kW01Bin); ++i) {
                const Op op = kW01Bin[i];
                MachineState st;
                const EvalResult got =
                    eval(e_bin(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                         {}, st);
                std::string why;
                ++cases;
                if (!w01_agree(got, st, w01_ref(op, a, b, w), w, why,
                               std::string(kW01BinName[i]) + "(" + w01_hex(a) + "," +
                                   w01_hex(b) + ")@w" + std::to_string(w))) {
                    ++bad;
                    if (first.empty()) first = why;
                }
            }
            for (std::size_t i = 0; i < std::size(kW01Cmp); ++i) {
                const Op op = kW01Cmp[i];
                MachineState st;
                const EvalResult got =
                    eval(e_cmp(op, e_const(w01_imm(a), w), e_const(w01_imm(b), w)),
                         {}, st);
                std::string why;
                ++cases;
                if (!w01_agree(got, st, w01_ref(op, a, b, w), 1, why,
                               std::string(kW01CmpName[i]) + "(" + w01_hex(a) + "," +
                                   w01_hex(b) + ")@w" + std::to_string(w))) {
                    ++bad;
                    if (first.empty()) first = why;
                }
            }
        }
        ck(bad == 0, "C': fixed-seed sweep w=" + std::to_string(w) + " eval==ref (" +
                         std::to_string(cases) + " cases)" +
                         (bad ? " [" + std::to_string(bad) + " bad, first: " + first + "]" : ""));
    }
}

// D. Every remaining width 9-63: boundary cross-product, so no width in the
// 1..64 domain is untested.
static void w01_check_intermediate_widths() {
    std::uint64_t cases = 0, bad = 0;
    std::string first;
    for (unsigned w = 9; w <= 63; ++w) {
        const std::uint64_t m = dynamo::bitvec_ref::mask(w);
        const std::uint64_t sign = std::uint64_t{1} << (w - 1);
        const std::uint64_t raw[] = {
            0, 1, 2, sign - 1, sign, sign + 1, m, m - 1,
            static_cast<std::uint64_t>(w - 1), static_cast<std::uint64_t>(w)};
        std::vector<std::uint64_t> vals;
        for (std::uint64_t x : raw) vals.push_back(x & m);
        w01_crosscheck_ops(w, vals, cases, bad, first);
    }
    ck(bad == 0, "D: widths 9-63 boundary cross-product eval==ref (" +
                     std::to_string(cases) + " cases)" +
                     (bad ? " [" + std::to_string(bad) + " bad, first: " + first + "]" : ""));
}

// E. docs/17 §12/§13: named edge vectors (independent of the reference impl) and
// the mixed-width tie-break, which the reference does not model.
static void w01_check_spot_and_mixed_width() {
    const long long i64min = -9223372036854775807LL - 1;
    // §12: signed division overflow is defined wraparound at every width.
    ck(sh(e_bin(Op::SDiv, C(-128, 8), C(-1, 8))) == 0x80,
       "§12 sdiv8(min8,-1) == 0x80 (defined)");
    ck(sh(e_bin(Op::SRem, C(-128, 8), C(-1, 8))) == 0x00,
       "§12 srem8(min8,-1) == 0");
    ck(sh(e_bin(Op::SDiv, C(-32768, 16), C(-1, 16))) == 0x8000,
       "§12 sdiv16(min16,-1) == 0x8000 (defined)");
    ck(sh(e_bin(Op::SDiv, C(i64min, 64), C(-1, 64))) == 0x8000000000000000ULL,
       "§12 sdiv64(min64,-1) == 0x8000000000000000 (defined)");
    ck(sh(e_bin(Op::SRem, C(i64min, 64), C(-1, 64))) == 0,
       "§12 srem64(min64,-1) == 0");
    // §6: truncated division and the sign of the remainder.
    ck(sh(e_bin(Op::SDiv, C(-7, 8), C(2, 8))) == 0xFD, "§6 sdiv8(-7,2) == -3");
    ck(sh(e_bin(Op::SRem, C(-7, 8), C(2, 8))) == 0xFF, "§6 srem8(-7,2) == -1");
    ck(sh(e_bin(Op::SRem, C(7, 8), C(-2, 8))) == 0x01, "§6 srem8(7,-2) == +1");
    ck(sh(e_bin(Op::SDiv, C(-7, 8), C(-2, 8))) == 0x03, "§6 sdiv8(-7,-2) == 3");
    // §5: saturating shift amounts at the real widths.
    ck(sh(e_bin(Op::Shl, C(1, 64), C(63, 64))) == 0x8000000000000000ULL,
       "§5 shl64(1,63) == 0x8000000000000000");
    ck(sh(e_bin(Op::AShr, C(i64min, 64), C(64, 64))) == ~0ULL,
       "§5 ashr64(min64,64) == all ones (sign fill, saturating)");
    ck(sh(e_bin(Op::AShr, C(0x7FFFFFFFFFFFFFFFLL, 64), C(64, 64))) == 0,
       "§5 ashr64(max64,64) == 0");
    ck(sh(e_bin(Op::Shl, C(1, 8), C(-1, 8))) == 0,
       "§5 shl8(1,0xFF) == 0 (shift amount is unsigned, 255 saturates)");
    // §6: unsigned division at the top of the domain.
    ck(sh(e_bin(Op::UDiv, C(-1, 64), C(3, 64))) == 0x5555555555555555ULL,
       "§6 udiv64(0xFFFFFFFFFFFFFFFF,3) == 0x5555555555555555");
    // §4: conversions are total in both directions.
    ck(sh(e_conv(Op::Zext, 8, C(0x1234, 16))) == 0x34,
       "§4 zext16->8 keeps low 8 bits");
    ck(sh(e_conv(Op::Trunc, 16, C(0x34, 8))) == 0x34,
       "§4 trunc8->16 zero-extends");
    ck(sh(e_conv(Op::Sext, 4, C(0xFF, 8))) == 0xF,
       "§4 sext8->4 keeps low 4 bits of the sign-extended value");
    ck(sh(e_conv(Op::Trunc, 32, C(-1, 64))) == 0xFFFFFFFFULL,
       "§4 trunc64->32 of 0xFFFF...F == 0xFFFFFFFF");

    // §13: mixed widths — operation width is max(), narrower operand is
    // zero-extended by masking (never sign-extended). These are normative
    // consequences, checked here independently of bitvec_ref.
    ck(sh(e_cmp(Op::Eq, C(-1, 8), C(255, 16))) == 1,
       "§13 eq_i8(-1) vs i16(255) == 1 (zero-extension)");
    ck(sh(e_cmp(Op::Eq, C(-1, 8), C(-1, 16))) == 0,
       "§13 eq_i8(-1) vs i16(-1) == 0");
    ck(sh(e_cmp(Op::SLT, C(-1, 8), C(1, 16))) == 0,
       "§13 slt_i8(-1) vs i16(1) == 0 (0xFF is +255 at ow=16)");
    ck(sh(e_bin(Op::Shl, C(1, 8), C(8, 16))) == 0x100,
       "§13 shl(1:i8, 8:i16) uses node width 16");
    ck(sh(e_bin(Op::Add, C(255, 8), C(1, 16))) == 0x100,
       "§13 add(0xFF:i8, 1:i16) computed at ow=16");
    ck(sh(e_bin(Op::UDiv, C(7, 32), C(2, 8))) == 3,
       "§13 udiv(7:i32, 2:i8) == 3 at ow=32");
}




int main() {
    // ---------- comparisons at operand width (instruction 83) --------------
    ck(sh(e_cmp(Op::Eq, C(2, 32), C(4, 32))) == 0, "eq_i32(2,4)==0");
    ck(sh(e_cmp(Op::Eq, C(7, 32), C(7, 32))) == 1, "eq_i32(7,7)==1");
    ck(sh(e_cmp(Op::Ne, C(2, 32), C(4, 32))) == 1, "ne_i32(2,4)==1");
    ck(sh(e_cmp(Op::SLT, C(-1, 32), C(1, 32))) == 1, "slt_i32(-1,1)==1");
    ck(sh(e_cmp(Op::SLT, C(1, 32), C(-1, 32))) == 0, "slt_i32(1,-1)==0");
    ck(sh(e_cmp(Op::SLE, C(-1, 32), C(-1, 32))) == 1, "sle_i32(-1,-1)==1");
    ck(sh(e_cmp(Op::SGT, C(1, 32), C(-1, 32))) == 1, "sgt_i32(1,-1)==1");
    ck(sh(e_cmp(Op::ULT, C(-1, 32), C(1, 32))) == 0, "ult_i32(0xFFFFFFFF,1)==0");
    ck(sh(e_cmp(Op::ULT, C(1, 32), C(-1, 32))) == 1, "ult_i32(1,0xFFFFFFFF)==1");
    ck(sh(e_cmp(Op::UGE, C(-1, 32), C(1, 32))) == 1, "uge_i32(0xFFFFFFFF,1)==1");
    {
        SemExpr p = e_cmp(Op::Eq, V("a", 32), V("b", 32));
        p.width = 1; // predicate result width, operands still 32-bit
        MachineState st;
        ck(eval(p, {{"a", {2, 32}}, {"b", {4, 32}}}, st).value.bits == 0,
           "predicate-width eq(2,4)==0 (operand-width compare)");
    }

    // ---------- conversions (instruction 83) ------------------------------
    ck((sh(e_conv(Op::Sext, 16, C(-1, 8))) & 0xFFFF) == 0xFFFF, "sext_i8_to_i16(-1)==0xFFFF");
    ck((sh(e_conv(Op::Sext, 16, C(0x7F, 8))) & 0xFFFF) == 0x007F, "sext_i8_to_i16(0x7F)==0x007F");
    ck((sh(e_conv(Op::Zext, 16, C(-1, 8))) & 0xFFFF) == 0x00FF, "zext_i8_to_i16(0xFF)==0x00FF");
    ck((sh(e_conv(Op::Trunc, 8, C(0x1234, 16))) & 0xFF) == 0x34, "trunc_i16_to_i8(0x1234)==0x34");
    ck(sh(e_conv(Op::Sext, 64, C(-1, 32))) == ~0ULL, "sext_i32_to_i64(-1)==0xFFFF...F");
    ck((sh(e_conv(Op::Bitcast, 8, C(0xABCD, 16))) & 0xFF) == 0xCD, "bitcast low 8 bits");

    // ---------- shifts at operand-width boundaries (instruction 83) -------
    ck(sh(e_bin(Op::Shl, C(1, 8), C(7, 8))) == 0x80, "shl8(1,7)==0x80");
    ck(sh(e_bin(Op::Shl, C(1, 8), C(8, 8))) == 0x00, "shl8(1,8)==0");
    ck(sh(e_bin(Op::Shl, C(1, 32), C(31, 32))) == 0x80000000ULL, "shl32(1,31)==0x80000000");
    ck(sh(e_bin(Op::Shl, C(1, 32), C(32, 32))) == 0x0ULL, "shl32(1,32)==0");
    ck(sh(e_bin(Op::LShr, C(0x80, 8), C(8, 8))) == 0x0ULL, "lshr8(0x80,8)==0");
    ck(sh(e_bin(Op::LShr, C(0x80000000ULL, 32), C(31, 32))) == 1, "lshr32(0x80000000,31)==1");
    ck(sh(e_bin(Op::AShr, C(0x80, 8), C(7, 8))) == 0xFF, "ashr8(0x80,7)==0xFF");
    ck(sh(e_bin(Op::AShr, C(0x80, 8), C(8, 8))) == 0xFF, "ashr8(0x80,8)==0xFF (sign fill)");
    ck(sh(e_bin(Op::AShr, C(0x7F, 8), C(8, 8))) == 0x00, "ashr8(0x7F,8)==0");
    ck(sh(e_bin(Op::Shl, C(1, 64), C(9999, 64))) == 0, "shl64(1,9999)==0 (no UB)");

    // ---------- modular arithmetic / division -----------------------------
    ck((sh(e_bin(Op::Add, C(-1, 32), C(2, 32))) & 0xFFFFFFFF) == 1, "add wraps mod 2^32");
    ck((sh(e_bin(Op::Mul, C(0x10000, 32), C(0x10000, 32))) & 0xFFFFFFFF) == 0, "mul wraps mod 2^32");
    ck((sh(e_unary(Op::Neg, C(-128, 8))) & 0xFF) == 0x80, "neg_i8(-128)==0x80");
    ck(sh(e_bin(Op::UDiv, C(7, 32), C(2, 32))) == 3, "udiv(7,2)==3");
    ck(sh(e_bin(Op::URem, C(7, 32), C(2, 32))) == 1, "urem(7,2)==1");
    ck((sh(e_bin(Op::SDiv, C(-7, 32), C(2, 32))) & 0xFFFFFFFF) == 0xFFFFFFFDULL, "sdiv(-7,2)==-3");
    ck((sh(e_bin(Op::SRem, C(-7, 32), C(2, 32))) & 0xFFFFFFFF) == 0xFFFFFFFFULL, "srem(-7,2)==-1");
    {
        MachineState a; (void)eval(e_bin(Op::UDiv, C(1, 32), C(0, 32)), {}, a);
        MachineState b; (void)eval(e_bin(Op::SDiv, C(1, 32), C(0, 32)), {}, b);
        ck(a.trapped && b.trapped, "division by zero traps (unsigned + signed)");
    }
    ck((sh(e_bin(Op::SDiv, C(-2147483647LL - 1, 32), C(-1, 32))) & 0xFFFFFFFF) == 0x80000000ULL,
       "sdiv(min32,-1)==min32 (defined wrap)");
    ck(sh(e_bin(Op::SRem, C(-2147483647LL - 1, 32), C(-1, 32))) == 0, "srem(min32,-1)==0 (defined)");

    // ---------- undefinedness / poison / budget ---------------------------
    ck(isundef(e_unary(Op::Neg, e_undef(32))), "Neg(Undef) undefined");
    ck(isundef(e_bin(Op::Add, e_undef(32), C(1, 32))), "Add(Undef,1) undefined");
    ck(isundef(e_cmp(Op::Eq, e_undef(32), C(1, 32))), "Eq(Undef,1) undefined");
    ck(isundef(e_select(e_undef(1), C(1, 32), C(2, 32))), "Select(Undef,..) undefined");
    {
        MachineState fst;
        auto fr = eval(e_freeze(e_undef(32)), {}, fst);
        ck(fr.defined && fr.value.bits == 0, "Freeze(Undef)==0 (defined)");
    }
    {
        MachineState st; (void)eval(e_store(C(4, 32), e_undef(32)), {}, st);
        MachineState st2; (void)eval(e_state_write("s", e_undef(32)), {}, st2);
        ck(!st.memory.count(4) && !st2.slots.count("s"),
           "Store/StateWrite(undef value) do not commit");
    }
    {
        MachineState st; st.max_steps = 0;
        ck(!eval(e_bin(Op::Add, C(1, 32), C(2, 32)), {}, st).defined && st.budget_exhausted,
           "max_steps=0 -> undefined + budget_exhausted");
    }
    {
        MachineState st; st.max_steps = 3;
        (void)eval(e_seq({C(1, 32), C(2, 32), C(3, 32), C(4, 32), C(5, 32)}), {}, st);
        ck(st.budget_exhausted, "Seq shares step budget");
    }

    // ---------- machine state --------------------------------------------
    {
        MachineState st;
        ck(!eval(e_state_read("absent", 32), {}, st).defined, "StateRead(unwritten) undefined");
        (void)eval(e_state_write("x", C(42, 32)), {}, st);
        ck(eval(e_state_read("x", 32), {}, st).value.bits == 42, "StateRead after write");
        ck(sh(e_load(32, C(0, 32))) == 0, "Load(unwritten memory)==0 (zero-init)");
    }

    // ---------- parallel (instructions 84) --------------------------------
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("y", C(2, 32))}), {}, st);
        ck(!st.trapped && st.slots["x"] == 1 && st.slots["y"] == 2, "parallel independent writes commit");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("x", C(1, 32))}), {}, st);
        ck(!st.trapped && st.slots["x"] == 1, "parallel identical writes: no conflict");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("x", C(2, 32))}), {}, st);
        ck(st.trapped && !st.slots.count("x"), "parallel conflicting writes trap, no commit");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_seq({e_state_write("x", C(1, 32))}), e_trap()}), {}, st);
        ck(st.trapped && !st.slots.count("x"), "parallel trapped child traps whole, no writes");
    }
    {
        MachineState st; st.max_steps = 3;
        (void)eval(e_parallel({C(1, 32), C(2, 32), C(3, 32), C(4, 32), C(5, 32)}), {}, st);
        ck(st.budget_exhausted, "parallel children share the step budget");
    }

    // ---------- calls ------------------------------------------------------
    {
        SemanticModel m("t");
        OperationDecl dbl{};
        dbl.name = "dbl"; dbl.representation = "custom";
        dbl.operands = {{"x", t_int(32)}};
        dbl.results = {{"r", t_int(32)}};
        dbl.semantics = e_bin(Op::Add, V("x", 32), V("x", 32));
        (void)m.add_operation(dbl);
        MachineState st;
        auto r = eval(e_call("dbl", {C(21, 32)}), {}, st, &m);
        ck(r.defined && (r.value.bits & 0xFFFFFFFF) == 42, "Call dbl(21)==42 via model");
        ck(!eval(e_call("nope", {}), {}, st, &m).defined, "Call unknown op undefined");
        ck(!eval(e_call("dbl", {e_undef(32)}), {}, st, &m).defined, "Call with undefined arg undefined");
    }

    // ---------- W01: docs/17 §11-§13 normative conformance ----------------
    // Exhaustive widths 1-4, the literal §11 table cells, the §12 boundary sets
    // at 8/16/32/64 plus a fixed-seed sweep, and the §13 mixed-width rules.
    // Every cross-check is eval-vs-bitvec_ref; a mismatch is a defect report.
    w01_check_exhaustive_widths();
    w01_check_doc_table(1, &kDocTbl1[0][0], kDocUn1_not, kDocUn1_neg);
    w01_check_doc_table(2, &kDocTbl2[0][0], kDocUn2_not, kDocUn2_neg);
    w01_check_edge_widths();
    w01_check_edge_sweep();
    w01_check_intermediate_widths();
    w01_check_spot_and_mixed_width();

    std::cout << "\n==== SEMANTIC VECTORS: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    return FAIL == 0 ? 0 : 1;
}
