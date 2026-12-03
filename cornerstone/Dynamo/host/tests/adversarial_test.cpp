// W11 -- adversarial correctness audit.
//
// Purpose: try to ADOPT an unsafe transition through the PUBLIC APIs and record
// what happens. Every check is either
//   * GUARD  -- the unsafe adoption is refused (a guard held), or
//   * HOLE   -- it is accepted (a defect). Holes are held to a registry: an
//               unregistered hole FAILS, and a registered hole that no longer
//               reproduces also FAILS (so the registry cannot outlive a fix).
// A suite that went green by weakening expectations is exactly what this file
// is designed to expose, so nothing here asserts implementation internals.
//
// Build:
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/adversarial_test.cpp
//       host/tests/adversarial_test.cpp -o /tmp/adversarial_test
//
// Exit status 0 only when every guard held and the hole registry is exact.
#include <dynamo/semantic.hpp>
#include <dynamo/proof_engine.hpp>

#if defined(__has_include)
#if __has_include(<dynamo/certificate.hpp>)
#include <dynamo/certificate.hpp>
#define W11_HAVE_CERT 1
#endif
#if __has_include(<dynamo/pipeline.hpp>)
#include <dynamo/pipeline.hpp>
#define W11_HAVE_PIPELINE 1
#endif
#if __has_include(<dynamo/exec_contract.hpp>)
#include <dynamo/exec_contract.hpp>
#define W11_HAVE_EXEC 1
#endif
#if __has_include(<dynamo/oracle.hpp>)
#include <dynamo/oracle.hpp>
#define W11_HAVE_ORACLE 1
#endif
#endif

#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace dynamo::sem;

// ---------------------------------------------------------------------------
// Harness
// ---------------------------------------------------------------------------
static int g_pass = 0;
static int g_fail = 0;
static int g_holes = 0;
static std::vector<std::string> g_failures;

static void guard(bool cond, const std::string &what) {
    if (cond) {
        ++g_pass;
        std::cout << "GUARD  " << what << "\n";
    } else {
        ++g_fail;
        g_failures.push_back(what);
        std::cout << "FAIL   " << what << "\n";
    }
}

// A defect is not papered over: it is reported loudly and registered. The
// registry below is the ONLY way a hole may pass, and it is checked both ways.
static const std::vector<std::string> &known_holes() {
    static const std::vector<std::string> r = {
        // Empty: the three findings from the audit round are fixed and their
        // reproductions now hold as guards. Re-adding an id here requires a
        // failing reproduction and an explicit A00 decision.
    };
    return r;
}

static void hole(const std::string &id, bool reproduces, const std::string &detail) {
    const bool registered =
        std::find(known_holes().begin(), known_holes().end(), id) != known_holes().end();
    if (!reproduces) {
        if (registered) {
            ++g_fail;
            g_failures.push_back("registered hole " + id + " no longer reproduces");
            std::cout << "FAIL   registered hole '" << id
                      << "' no longer reproduces -- remove it from the registry ("
                      << detail << ")\n";
        } else {
            ++g_pass;
            std::cout << "GUARD  hole '" << id << "' not reproducible (" << detail << ")\n";
        }
        return;
    }
    ++g_holes;
    if (registered) {
        std::cout << "HOLE*  " << id << " (pinned defect): " << detail << "\n";
    } else {
        ++g_fail;
        g_failures.push_back("unregistered hole " + id);
        std::cout << "HOLE!  " << id << " (UNREGISTERED DEFECT): " << detail << "\n";
    }
}

static std::string q(uint64_t v, unsigned w) {
    std::ostringstream o;
    o << v << ":i" << w;
    return o.str();
}
static SemExpr C(long long v, unsigned w) { return e_const(v, w); }
static SemExpr V(std::string n, unsigned w) { return e_var(std::move(n), w); }

static void banner(const std::string &s) {
    std::cout << "\n== " << s << " ==\n";
}

// ===========================================================================
// 1. Independent evaluator of the SMT-LIB term fragment the encoder emits.
//
// This is written against SMT-LIB semantics only (QF_BV + ite + booleans); it
// never calls back into sem::eval or into the encoder. It exists so the
// encoder can be compared against the canonical evaluator on RANDOM terms
// rather than on the handful of fixed probes the unit tests use.
// ===========================================================================
namespace smtx {

struct Node {
    std::string atom;
    std::vector<Node> kids;
    bool leaf() const { return kids.empty(); }
};

struct Bits {
    uint64_t v = 0;
    unsigned w = 1;
};

struct Val {
    bool is_bool = false;
    bool b = false;
    Bits bits;
};

struct Fail {
    std::string why;
};

class Reader {
public:
    explicit Reader(const std::string &s) : s_(s) {}
    Node parse() {
        Node n = one();
        ws();
        if (i_ != s_.size()) throw Fail{"trailing input in SMT term: " + s_.substr(i_)};
        return n;
    }

private:
    void ws() {
        while (i_ < s_.size() &&
               (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\t' || s_[i_] == '\r'))
            ++i_;
    }
    Node one() {
        ws();
        if (i_ >= s_.size()) throw Fail{"unexpected end of SMT term"};
        if (s_[i_] == '(') {
            ++i_;
            Node n;
            for (;;) {
                ws();
                if (i_ >= s_.size()) throw Fail{"unbalanced '(' in SMT term"};
                if (s_[i_] == ')') {
                    ++i_;
                    return n;
                }
                n.kids.push_back(one());
            }
        }
        if (s_[i_] == ')') throw Fail{"unexpected ')' in SMT term"};
        std::size_t start = i_;
        while (i_ < s_.size() && s_[i_] != ' ' && s_[i_] != '(' && s_[i_] != ')' &&
               s_[i_] != '\n' && s_[i_] != '\t' && s_[i_] != '\r')
            ++i_;
        Node n;
        n.atom = s_.substr(start, i_ - start);
        return n;
    }
    const std::string &s_;
    std::size_t i_ = 0;
};

static uint64_t mask(unsigned w) {
    if (w >= 64) return ~uint64_t{0};
    if (w == 0) return 0;
    return (uint64_t{1} << w) - 1;
}
static Bits trim(uint64_t v, unsigned w) { return Bits{v & mask(w), w}; }
static bool neg(Bits a) { return ((a.v >> (a.w - 1)) & 1) != 0; }
static uint64_t sext_bits(Bits a) {
    if (a.w >= 64) return a.v;
    return neg(a) ? (a.v | ~mask(a.w)) : a.v;
}

class Eval {
public:
    explicit Eval(const std::map<std::string, Bits> &env) : env_(env) {}

    Val eval(const Node &n) {
        if (n.leaf()) return atom(n.atom);
        // Indexed operators: ((_ zero_extend k) t), ((_ extract h l) t), ...
        if (!n.kids.empty() && !n.kids[0].leaf() && n.kids[0].kids.size() >= 3 &&
            n.kids[0].kids[0].atom == "_") {
            if (n.kids.size() != 2) throw Fail{"indexed operator needs exactly one operand"};
            const Node &arg = n.kids[1];
            const std::string &idx = n.kids[0].kids[1].atom;
            if (idx == "zero_extend") {
                Val v = eval(arg);
                unsigned k = (unsigned)std::stoul(n.kids[0].kids[2].atom);
                if (v.is_bool) throw Fail{"zero_extend over Bool"};
                return bitv(v.bits.v, v.bits.w + k);
            }
            if (idx == "sign_extend") {
                Val v = eval(arg);
                unsigned k = (unsigned)std::stoul(n.kids[0].kids[2].atom);
                if (v.is_bool) throw Fail{"sign_extend over Bool"};
                return bitv(sext_bits(v.bits), v.bits.w + k);
            }
            if (idx == "extract") {
                Val v = eval(arg);
                unsigned hi = (unsigned)std::stoul(n.kids[0].kids[2].atom);
                unsigned lo = (unsigned)std::stoul(n.kids[0].kids[3].atom);
                if (v.is_bool) throw Fail{"extract over Bool"};
                return bitv(v.bits.v >> lo, hi - lo + 1);
            }
            throw Fail{"unsupported indexed operator '" + idx + "'"};
        }
        const std::string &h = head(n);
        if (h == "_") return bits_literal(n);              // (_ bvN W)
        if (h == "ite") {
            Val c = eval(kid(n, 0));
            if (!c.is_bool) throw Fail{"ite condition is not Bool"};
            return eval(kid(n, c.b ? 1 : 2));
        }
        if (h == "=" || h == "distinct") {
            Val a = eval(kid(n, 0)), b = eval(kid(n, 1));
            bool eq;
            if (a.is_bool != b.is_bool) throw Fail{"= over mismatched sorts"};
            if (a.is_bool) eq = (a.b == b.b);
            else {
                if (a.bits.w != b.bits.w) throw Fail{"= over widths " + std::to_string(a.bits.w) +
                                                     "/" + std::to_string(b.bits.w)};
                eq = a.bits.v == b.bits.v;
            }
            return boolv(h == "=" ? eq : !eq);
        }
        if (h == "and") {
            bool r = true;
            for (std::size_t i = 1; i < n.kids.size(); ++i) {
                Val v = eval(n.kids[i]);
                if (!v.is_bool) throw Fail{"and over a non-Bool"};
                r = r && v.b;
            }
            return boolv(r);
        }
        if (h == "or") {
            bool r = false;
            for (std::size_t i = 1; i < n.kids.size(); ++i) {
                Val v = eval(n.kids[i]);
                if (!v.is_bool) throw Fail{"or over a non-Bool"};
                r = r || v.b;
            }
            return boolv(r);
        }
        if (h == "not") {
            Val v = eval(kid(n, 0));
            if (!v.is_bool) throw Fail{"not over a non-Bool"};
            return boolv(!v.b);
        }
        if (h == "bvnot" || h == "bvneg") {
            Val a0 = eval(kid(n, 0));
            if (a0.is_bool) throw Fail{h + " over Bool"};
            return bitv(h == "bvnot" ? ~a0.bits.v : (~a0.bits.v + 1), a0.bits.w);
        }
        Val a = eval(kid(n, 0));
        Val b = eval(kid(n, 1));
        if (a.is_bool || b.is_bool) throw Fail{"bitvector op over Bool: " + h};
        if (a.bits.w != b.bits.w)
            throw Fail{"width mismatch in " + h + ": " + std::to_string(a.bits.w) + " vs " +
                       std::to_string(b.bits.w)};
        const unsigned w = a.bits.w;
        const uint64_t x = a.bits.v, y = b.bits.v;
        if (h == "bvadd") return bitv(x + y, w);
        if (h == "bvsub") return bitv(x - y, w);
        if (h == "bvmul") return bitv(x * y, w);
        if (h == "bvand") return bitv(x & y, w);
        if (h == "bvor") return bitv(x | y, w);
        if (h == "bvxor") return bitv(x ^ y, w);
        if (h == "bvnot") return bitv(~x, w);
        if (h == "bvneg") return bitv(~x + 1, w);
        if (h == "bvshl") return bitv(x << (y % 64), w);        // SMT: shifts are total
        if (h == "bvlshr") return bitv(x >> (y % 64), w);
        if (h == "bvashr") {
            uint64_t r;
            if (y >= w) r = neg(a.bits) ? mask(w) : 0;
            else r = static_cast<uint64_t>(static_cast<int64_t>(sext_bits(a.bits)) >>
                                           (y & 63));
            return bitv(r, w);
        }
        if (h == "bvudiv") return bitv(y == 0 ? mask(w) : x / y, w);
        if (h == "bvurem") return bitv(y == 0 ? x : x % y, w);
        if (h == "bvsdiv") {
            const int64_t sa = (int64_t)sext_bits(a.bits), sb = (int64_t)sext_bits(b.bits);
            if (sb == 0) return bitv(neg(a.bits) ? 1 : mask(w), w);  // total in SMT
            const int64_t minw = (w >= 64) ? INT64_MIN : -(int64_t)(uint64_t{1} << (w - 1));
            if (sa == minw && sb == -1) return bitv((uint64_t)minw, w);
            return bitv((uint64_t)(sa / sb), w);
        }
        if (h == "bvsrem") {
            const int64_t sa = (int64_t)sext_bits(a.bits), sb = (int64_t)sext_bits(b.bits);
            if (sb == 0) return bitv(x, w);
            const int64_t minw = (w >= 64) ? INT64_MIN : -(int64_t)(uint64_t{1} << (w - 1));
            if (sa == minw && sb == -1) return bitv(0, w);
            return bitv((uint64_t)(sa % sb), w);
        }
        if (h == "bvult") return boolv(x < y);
        if (h == "bvule") return boolv(x <= y);
        if (h == "bvugt") return boolv(x > y);
        if (h == "bvuge") return boolv(x >= y);
        if (h == "bvslt") return boolv((int64_t)sext_bits(a.bits) < (int64_t)sext_bits(b.bits));
        if (h == "bvsle") return boolv((int64_t)sext_bits(a.bits) <= (int64_t)sext_bits(b.bits));
        if (h == "bvsgt") return boolv((int64_t)sext_bits(a.bits) > (int64_t)sext_bits(b.bits));
        if (h == "bvsge") return boolv((int64_t)sext_bits(a.bits) >= (int64_t)sext_bits(b.bits));
        throw Fail{"unsupported SMT operator '" + h + "'"};
    }

private:
    const std::string &head(const Node &n) {
        if (n.kids.empty() || !n.kids[0].leaf())
            throw Fail{"non-atom operator head"};
        return n.kids[0].atom;
    }
    const Node &kid(const Node &n, std::size_t i) {
        if (i + 1 >= n.kids.size())
            throw Fail{"missing operand " + std::to_string(i) + " in ('" +
                       (n.kids.empty() ? std::string("?") : n.kids[0].atom) + "')"};
        return n.kids[i + 1];
    }
    static Val boolv(bool b) {
        Val v;
        v.is_bool = true;
        v.b = b;
        return v;
    }
    static Val bitv(uint64_t x, unsigned w) {
        Val v;
        v.bits = trim(x, w);
        return v;
    }
    Val atom(const std::string &a) {
        if (a == "true") return boolv(true);
        if (a == "false") return boolv(false);
        if (a.size() > 2 && a[0] == '#' && a[1] == 'b')
            return bitv(std::stoull(a.substr(2), nullptr, 2), (unsigned)a.size() - 2);
        auto it = env_.find(a);
        if (it == env_.end()) throw Fail{"unbound SMT symbol '" + a + "'"};
        return bitv(it->second.v, it->second.w);
    }
    Val bits_literal(const Node &n) {
        // (_ bvN W)
        if (n.kids.size() != 3) throw Fail{"malformed (_ bvN W)"};
        const std::string &lit = n.kids[1].atom;
        if (lit.rfind("bv", 0) != 0) throw Fail{"not a bitvector literal: " + lit};
        unsigned w = (unsigned)std::stoul(n.kids[2].atom);
        uint64_t v = std::stoull(lit.substr(2));
        return bitv(v, w);
    }
    std::map<std::string, Bits> env_;
};

// Same symbol rule as the encoder; kept here so the harness does not depend on
// the encoder's internals to look up variables.
static std::string sym(const std::string &name) {
    static const char *hex = "0123456789ABCDEF";
    std::string r = "v_";
    for (unsigned char c : name) {
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            c == '_')
            r += (char)c;
        else {
            r += '_';
            r += hex[(c >> 4) & 0xF];
            r += hex[c & 0xF];
        }
    }
    return r;
}

} // namespace smtx

// ===========================================================================
// 2. Differential fuzz: encoder vs canonical evaluator on RANDOM terms.
// ===========================================================================
namespace fuzz {

struct Rng {
    std::mt19937_64 g;
    explicit Rng(uint64_t seed) : g(seed) {}
    unsigned pick(unsigned n) { return (unsigned)(g() % n); }
    uint64_t bits() { return g(); }
};

static unsigned width_of(Rng &r) {
    static const unsigned ws[] = {1, 2, 3, 4, 5, 7, 8, 13, 16};
    return ws[r.pick(9)];
}

// Build a WELL-FORMED node: declared width matches the model's type rules, so a
// disagreement is a semantic bug rather than a type error.
static SemExpr gen(Rng &r, unsigned depth, unsigned W) {
    if (depth == 0 || r.pick(100) < 22) {
        if (r.pick(2) == 0) return C((long long)r.bits(), W);
        return V("g" + std::to_string(W) + "_" + std::to_string(r.pick(2)), W);
    }
    switch (r.pick(10)) {
    case 0: {
        static const Op ops[] = {Op::Add, Op::Sub, Op::Mul, Op::And, Op::Or, Op::Xor};
        return e_bin(ops[r.pick(6)], gen(r, depth - 1, W), gen(r, depth - 1, W));
    }
    case 1: {
        static const Op ops[] = {Op::Shl, Op::LShr, Op::AShr};
        return e_bin(ops[r.pick(3)], gen(r, depth - 1, W), gen(r, depth - 1, W));
    }
    case 2: {
        static const Op ops[] = {Op::UDiv, Op::URem, Op::SDiv, Op::SRem};
        return e_bin(ops[r.pick(4)], gen(r, depth - 1, W), gen(r, depth - 1, W));
    }
    case 3: {
        static const Op ops[] = {Op::Not, Op::Neg};
        SemExpr a = gen(r, depth - 1, W);
        SemExpr n = e_unary(ops[r.pick(2)], a);
        n.width = W;
        return n;
    }
    case 4: {
        static const Op ops[] = {Op::Zext, Op::Sext, Op::Trunc, Op::Bitcast};
        const Op o = ops[r.pick(4)];
        unsigned V1 = r.pick(2) ? W : width_of(r);
        return e_conv(o, W, gen(r, depth - 1, V1));
    }
    case 5: {
        static const Op ops[] = {Op::Eq,  Op::Ne,  Op::ULT, Op::ULE, Op::UGT,
                                 Op::UGE, Op::SLT, Op::SLE, Op::SGT, Op::SGE};
        SemExpr a = gen(r, depth - 1, r.pick(2) ? W : width_of(r));
        SemExpr b = gen(r, depth - 1, r.pick(2) ? W : width_of(r));
        SemExpr n = e_bin(ops[r.pick(10)], a, b);
        n.width = W; // predicate zero-extended to the declared width (docs/17 §3)
        return n;
    }
    case 6: {
        SemExpr c = gen(r, depth - 1, r.pick(2) ? W : width_of(r));
        SemExpr t = gen(r, depth - 1, W);
        SemExpr f = gen(r, depth - 1, W);
        return e_select(c, t, f);
    }
    default:
        return e_bin(Op::Add, gen(r, depth - 1, W), gen(r, depth - 1, W));
    }
}

struct Stats {
    unsigned cases = 0;
    unsigned unsupported = 0;
    unsigned defined_match = 0;
    unsigned value_match = 0;
    unsigned undef_skipped = 0;
};

static std::string env_str(const std::map<std::string, Value> &env) {
    std::string s;
    for (const auto &kv : env)
        s += (s.empty() ? "" : ",") + kv.first + "=" + q(kv.second.bits, kv.second.width);
    return s;
}

// Returns the number of genuine disagreements (value or definedness).
static unsigned run(unsigned cases, uint64_t seed, Stats &st, std::string &example) {
    unsigned bad = 0;
    Rng rng(seed);
    for (unsigned n = 0; n < cases; ++n) {
        const unsigned W = width_of(rng);
        SemExpr e = gen(rng, 4, W);
        const std::string sexp = expr_to_sexp(e);

        a06::EncodedTerm et;
        bool encodable = true;
        try {
            et = a06::encode_term(e);
        } catch (const a06::UnsupportedSemantics &) {
            encodable = false;
        }
        ++st.cases;

        // Random assignment of the (width-qualified) variable names.
        std::map<std::string, Value> env;
        std::map<std::string, smtx::Bits> senv;
        for (const auto &kv : a06::free_variables(e)) {
            Value v{rng.bits(), kv.second};
            v.bits &= mask_of(kv.second);
            env[kv.first] = v;
            senv[smtx::sym(kv.first)] = smtx::Bits{v.bits, kv.second};
        }

        MachineState s;
        const EvalResult er = eval(e, env, s, nullptr);

        if (!encodable) {
            ++st.unsupported;
            continue;
        }

        smtx::Val dv, vv;
        try {
            dv = smtx::Eval(senv).eval(smtx::Reader(et.defined).parse());
            vv = smtx::Eval(senv).eval(smtx::Reader(et.value).parse());
        } catch (const smtx::Fail &f) {
            ++bad;
            example = "cannot interpret emitted term: " + f.why + "  term=" + sexp +
                      "\n    value=" + et.value + "\n    defined=" + et.defined;
            continue;
        }
        const bool enc_defined = dv.is_bool && dv.b;
        const bool eval_defined = er.defined && !s.trapped && !s.budget_exhausted;

        if (enc_defined != eval_defined) {
            ++bad;
            example = "DEFINEDNESS DISAGREEMENT encoder=" +
                      std::string(enc_defined ? "defined" : "undefined") + " eval=" +
                      (eval_defined ? "defined" : "undefined") + " (" +
                      (s.trapped ? s.trap_reason : std::string("no trap")) + ") env={" +
                      env_str(env) + "} term=" + sexp + "\n    defined-condition=" +
                      et.defined;
            continue;
        }
        ++st.defined_match;
        if (!eval_defined) {
            ++st.undef_skipped;
            continue;
        }
        if (vv.is_bool || vv.bits.w != er.value.width ||
            (vv.bits.v & mask_of(er.value.width)) != (er.value.bits & mask_of(er.value.width))) {
            ++bad;
            example = "VALUE DISAGREEMENT encoder=" + q(vv.bits.v, vv.bits.w) +
                      " eval=" + q(er.value.bits, er.value.width) + " env={" +
                      env_str(env) + "} term=" + sexp + "\n    value-term=" + et.value;
            continue;
        }
        ++st.value_match;
    }
    return bad;
}

} // namespace fuzz

static void section_smt_encoder() {
    banner("SMT encoder: differential fuzz against sem::eval (random terms)");
    fuzz::Stats st;
    const uint64_t seeds[] = {0xA11ULL, 2, 3, 4};
    unsigned bad = 0;
    for (uint64_t s : seeds) {
        std::string example;
        bad += fuzz::run(400, s, st, example);
        if (!example.empty()) std::cout << "  example: " << example << "\n";
    }
    std::cout << "  cases=" << st.cases << " encodable=" << (st.cases - st.unsupported)
              << " definedness-agree=" << st.defined_match
              << " undefined-skipped=" << st.undef_skipped
              << " values-agree=" << st.value_match << " disagreements=" << bad << "\n";
    guard(bad == 0, "encoder agrees with sem::eval on definedness AND value over random terms");
    guard(st.value_match > 1000, "fuzz exercised a non-trivial number of defined cases (" +
                                     std::to_string(st.value_match) + ")");
    guard(st.unsupported == 0, "every generated pure term is encodable (no silent coverage gap)");
}

static void section_encoder_rejects() {
    banner("SMT encoder: unsupported memory/effects/undefinedness are REJECTED");
    auto refuses = [](const SemExpr &e, const char *what) {
        bool threw = false;
        try {
            (void)a06::encode_term(e);
        } catch (const a06::UnsupportedSemantics &) {
            threw = true;
        }
        guard(threw, std::string("encode_term refuses ") + what +
                        " (an explicit conservative outcome, never an approximation)");
        guard(!a06::supported_for_smt_conditional(e), std::string("supported_for_smt_conditional(")
                                                          + what + ") == false");
    };
    refuses(e_load(32, C(0, 8)), "a 32-bit load (byte assembly would be guessed)");
    refuses(e_store(C(0, 8), C(1, 8)), "store");
    refuses(e_state_write("r", C(1, 8)), "state write");
    refuses(e_state_read("r", 8), "state read");
    refuses(e_seq({C(1, 8)}), "Seq");
    refuses(e_parallel({C(1, 8)}), "Parallel");
    refuses(e_trap(), "Trap");
    refuses(e_undef(8), "Undef");
    refuses(e_poison(8), "Poison");
    refuses(e_freeze(e_undef(8)), "Freeze");
    refuses(e_call("f", {C(1, 8)}), "Call");
    // Division is admissible only through the definedness-conditional encoder.
    bool strict_threw = false;
    try {
        (void)a06::to_smtlib2(e_bin(Op::UDiv, C(7, 8), C(0, 8)));
    } catch (const a06::UnsupportedSemantics &) {
        strict_threw = true;
    }
    guard(strict_threw, "total-term encoder refuses trapping division (would silently change "
                        "behaviour)");
    guard(a06::supported_for_smt_conditional(e_bin(Op::UDiv, C(7, 8), C(0, 8))),
          "conditional encoder accepts division and emits an explicit definedness guard");
}

// ===========================================================================
// 3. Committed-write capture: can a conflicting write still slip through?
// ===========================================================================
namespace wl {

struct Run {
    EvalResult r;
    MachineState st;
};

static Run go(const SemExpr &e, MachineState seed, const SemanticModel *model = nullptr,
              std::map<std::string, Value> env = {}) {
    Run out;
    out.r = eval(e, env, seed, model);
    out.st = std::move(seed);
    return out;
}

static MachineState slot_state(const std::string &n, uint64_t v) {
    MachineState s;
    s.slots[n] = v;
    return s;
}
static MachineState mem_state(uint64_t a, uint64_t v) {
    MachineState s;
    s.memory[a] = v;
    return s;
}

static bool conflict(const Run &x) {
    return x.st.trapped && x.st.trap_reason == "parallel write conflict";
}

} // namespace wl

static void section_write_log() {
    banner("Parallel write capture: conflicting writes must not slip through");
    using wl::go;

    // (a) D-1 regression shapes: an unchanged write is still a write.
    {
        auto x = go(e_parallel({e_state_write("a", C(1, 8)), e_state_write("a", C(2, 8))}),
                    wl::slot_state("a", 1));
        guard(wl::conflict(x) && x.st.slots["a"] == 1 && x.st.write_log.empty(),
              "conflict where the FIRST child writes back the pre-state value: traps and "
              "commits nothing (D-1 shape)");
    }
    {
        auto x = go(e_parallel({e_state_write("a", C(2, 8)), e_state_write("a", C(1, 8))}),
                    wl::slot_state("a", 1));
        guard(wl::conflict(x) && x.st.slots["a"] == 1 && x.st.write_log.empty(),
              "conflict where the SECOND child writes back the pre-state value: traps and "
              "commits nothing");
    }
    {
        auto x = go(e_parallel({e_store(C(0, 8), C(7, 8)), e_store(C(0, 8), C(9, 8))}),
                    wl::mem_state(0, 7));
        guard(wl::conflict(x) && x.st.memory[0] == 7 && x.st.write_log.empty(),
              "memory conflict at a pre-existing value: traps, memory preserved, log empty");
    }

    // (b) address masking must not create a false negative.
    {
        // 8-bit address operands: 256 aliases address 0.
        auto x = go(e_parallel({e_store(C(0, 8), C(5, 8)), e_store(C(256, 8), C(7, 8))}),
                    MachineState{});
        guard(wl::conflict(x), "aliased addresses (256 & 0xFF == 0) are still a conflict");
    }

    // (c) intra-child sequential writes collapse to the LAST value.
    {
        auto x = go(e_parallel({e_seq({e_state_write("a", C(1, 8)), e_state_write("a", C(2, 8))}),
                                e_state_write("a", C(2, 8))}),
                    MachineState{});
        guard(!x.st.trapped && x.st.slots["a"] == 2,
              "intra-child writes collapse to the last value and are not a self-conflict");
    }
    {
        auto x = go(e_parallel({e_seq({e_state_write("a", C(1, 8)), e_state_write("a", C(2, 8))}),
                                e_state_write("a", C(1, 8))}),
                    MachineState{});
        guard(wl::conflict(x),
              "a child's EARLIER (overwritten) write does not mask a real conflict on its "
              "final value");
    }

    // (d) nested Parallel commits are observed by the enclosing construct.
    {
        auto x = go(e_parallel({e_parallel({e_state_write("a", C(1, 8))}),
                                e_state_write("a", C(2, 8))}),
                    MachineState{});
        guard(wl::conflict(x), "a nested Parallel's committed write conflicts with a sibling");
    }

    // (e) call writes are logged in the caller's state.
    {
        SemanticModel m("w11");
        OperationDecl op;
        op.name = "w1";
        op.semantics = e_state_write("a", C(1, 8));
        m.add_operation(op);
        OperationDecl op2;
        op2.name = "w2";
        op2.semantics = e_state_write("a", C(2, 8));
        m.add_operation(op2);
        auto x = go(e_parallel({e_call("w1", {}), e_call("w2", {})}), MachineState{}, &m);
        guard(wl::conflict(x), "writes performed inside a Call are captured and can conflict");
    }

    // (f) fail-closed on a trapped child: no write from anywhere in the construct.
    {
        auto x = go(e_parallel({e_store(C(0, 8), C(5, 8)), e_trap()}), MachineState{});
        guard(x.st.trapped && x.st.memory.empty() && x.st.write_log.empty(),
              "a trapping child discards the sibling's write and leaves no log record");
    }
    {
        auto x = go(e_parallel({e_seq({e_store(C(0, 8), C(5, 8)),
                                       e_parallel({e_store(C(1, 8), C(6, 8))}),
                                       e_trap()}),
                                e_store(C(2, 8), C(9, 8))}),
                    MachineState{});
        guard(x.st.trapped && x.st.memory.empty() && x.st.write_log.empty(),
              "writes before a trap, including a nested commit, leave no trace (P4e/P8)");
    }

    // (g) a store of an undefined value is not a write at all.
    {
        auto x = go(e_parallel({e_store(C(0, 8), e_undef(8)), e_store(C(0, 8), C(9, 8))}),
                    MachineState{});
        guard(!x.st.trapped && x.st.memory[0] == 9 && x.st.write_log.size() == 1,
              "store(addr, undef) commits and logs nothing, so it cannot conflict");
    }

    // (h) budget exhaustion inside the construct commits nothing.
    {
        MachineState s;
        s.max_steps = 1;
        auto x = go(e_parallel({e_store(C(0, 8), C(5, 8)), e_store(C(0, 8), C(6, 8))}), s);
        guard(x.st.budget_exhausted && x.st.memory.empty() && x.st.write_log.empty(),
              "budget exhaustion inside Parallel commits nothing (P9a)");
    }

    // (i) memory and slot namespaces are independent.
    {
        auto x = go(e_parallel({e_store(C(0, 8), C(1, 8)), e_state_write("a", C(2, 8))}),
                    MachineState{});
        guard(!x.st.trapped && x.st.memory[0] == 1 && x.st.slots["a"] == 2,
              "a memory write and a slot write to 'the same key' are not a conflict");
    }

    // (j) I-2: a void child makes the construct value-less even when a later
    // child produces a value -- and it must not suppress the committed write.
    {
        auto x = go(e_parallel({e_store(C(0, 8), C(1, 8)), C(7, 8)}), MachineState{});
        guard(!x.r.defined && x.st.memory[0] == 1,
              "Parallel(store, value) yields NO value (I-2) but still commits the write");
    }

    // (k) commit is not rolled back by a later failure elsewhere (P9b).
    {
        auto x = go(e_seq({e_parallel({e_state_write("a", C(1, 8))}), e_trap()}), MachineState{});
        guard(x.st.trapped && x.st.slots["a"] == 1 && x.st.write_log.size() == 1,
              "a completed Parallel's commit survives a subsequent trap (P9b)");
    }

    // (l) a write whose value is unchanged is still ONE log record (P4a).
    {
        auto x = go(e_parallel({e_state_write("a", C(1, 8)), e_state_write("a", C(1, 8))}),
                    wl::slot_state("a", 1));
        guard(!x.st.trapped && x.st.write_log.size() == 1,
              "two children writing the SAME value log exactly one record and do not trap");
    }
}


// ===========================================================================
// 3b. FOUND DEFECT: freeze on a VOID node manufactures a "defined" value
//     (docs/18 T7 + U2 "no parent invents a value", I-2 value rule)
// ===========================================================================
static void section_freeze_void() {
    banner("freeze over a statement/void node (T7, U2, I-2)");
    auto st_res = [](const SemExpr &e) {
        MachineState s;
        EvalResult r = eval(e, {}, s, nullptr);
        return std::make_pair(r, s);
    };
    {
        auto x = st_res(e_store(C(0, 8), C(5, 8)));
        guard(!x.first.defined, "a store is VOID: its result is not a defined value (T7)");
    }
    {
        auto x = st_res(e_freeze(e_store(C(0, 8), C(5, 8))));
        hole("freeze-manufactures-void-value", x.first.defined,
             "freeze(store) reports defined=true (width " +
                 std::to_string(x.first.value.width) +
                 ") although a statement has no value to define (T7); freeze is a "
                 "definition point for VALUES only");
    }
    {
        // The observable consequence, and why I-2 is circumvented: a void child
        // must make the construct value-less, but freeze makes it "defined".
        auto plain = st_res(e_parallel({e_store(C(0, 8), C(5, 8)), C(7, 8)}));
        auto frozen = st_res(e_parallel({e_freeze(e_store(C(0, 8), C(5, 8))), C(7, 8)}));
        guard(!plain.first.defined && plain.second.memory[0] == 5,
              "Parallel(store, 7) is value-less (I-2) and still commits the store");
        hole("freeze-manufactures-void-value",
             frozen.first.defined && frozen.first.value.bits == 7,
             "Parallel(freeze(store), 7) RETURNS THE VALUE 7: a width-0 (void) child is "
             "reported as value-producing, so I-2 ('if any child is not value-producing "
             "the construct produces no value') is bypassed by wrapping the statement in "
             "freeze");
    }
    {
        // Same root cause, "no-manufacture" reading: an undefined statement's
        // result must stay undefined (T6/T7 + U2); freeze turns it into a
        // defined width-0 value.
        auto x = st_res(e_freeze(e_store(e_undef(8), C(5, 8))));
        hole("freeze-manufactures-void-value", x.first.defined && x.second.memory.empty(),
             "freeze(store(undef, 5)) yields defined=true (width 0) from an undefined "
             "statement that committed nothing (U2 no-manufacture)");
    }
}

static void section_undefined() {
    banner("Undefinedness/poison: no node may manufacture a value");
    auto undef = [](const SemExpr &e, const char *what) {
        MachineState s;
        EvalResult r = eval(e, {}, s, nullptr);
        guard(!r.defined && !s.trapped,
              std::string(what) + " is undefined and NOT a trap (U2/U4)");
    };
    undef(e_bin(Op::Add, e_undef(8), C(1, 8)), "Add(undef, 1)");
    undef(e_bin(Op::Eq, e_undef(8), e_undef(8)), "Eq(undef, undef) (must not yield 1)");
    undef(e_bin(Op::ULT, C(1, 8), e_poison(8)), "ULT(1, poison)");
    undef(e_select(e_undef(8), C(1, 8), C(2, 8)), "Select(undef, 1, 2) (must not choose)");
    undef(e_unary(Op::Not, e_undef(8)), "Not(undef)");
    undef(e_conv(Op::Sext, 16, e_undef(8)), "Sext(16, undef)");

    // Freeze is the ONLY definition point, and it must not launder failures.
    {
        MachineState s;
        EvalResult r = eval(e_freeze(e_undef(8)), {}, s, nullptr);
        guard(r.defined && r.value.bits == 0 && !s.trapped, "freeze(undef) == 0, defined (U3)");
    }
    {
        MachineState s;
        EvalResult r = eval(e_freeze(e_trap()), {}, s, nullptr);
        guard(!r.defined && s.trapped, "freeze(Trap) is undefined and stays trapped (U7)");
    }
    {
        MachineState s;
        EvalResult r = eval(e_freeze(e_bin(Op::UDiv, C(7, 8), C(0, 8))), {}, s, nullptr);
        guard(!r.defined && s.trapped, "freeze(div-by-zero) is undefined and stays trapped (U8)");
    }
    {
        MachineState s;
        s.max_steps = 0;
        EvalResult r = eval(e_freeze(C(1, 8)), {}, s, nullptr);
        guard(!r.defined && s.budget_exhausted,
              "freeze(.) under budget exhaustion yields no value and keeps the flag (U9)");
    }
    {
        // A laundering freeze cannot hide a trap from an enclosing Parallel.
        MachineState s;
        auto x = wl::go(e_parallel({e_freeze(e_trap()), e_state_write("a", C(1, 8))}), s);
        guard(x.st.trapped && x.st.slots.empty() && x.st.write_log.empty(),
              "freeze inside a Parallel child cannot hide the trap (U10)");
    }
}

// ===========================================================================
// 4. Replayable certificates (dynamo.certificate/v2)
// ===========================================================================
#ifdef W11_HAVE_CERT
namespace sc = dynamo::sem::cert;

static void never_proved(const sc::ReplayResult &r, const std::string &what) {
    guard(r.status != sc::ReplayStatus::Proved,
          what + " -> " + std::string(sc::replay_status_name(r.status)) + " [" + r.code + "]");
}
static void expect_status(const sc::ReplayResult &r, sc::ReplayStatus st,
                          const std::string &what) {
    guard(r.status == st, what + " -> expected " +
                              std::string(sc::replay_status_name(st)) + ", got " +
                              std::string(sc::replay_status_name(r.status)) + " [" + r.code +
                              "] " + r.detail);
}

static std::string drop_key(const std::string &text, const std::string &key) {
    dynamo::sem::json::J j = dynamo::sem::json::parse(text);
    std::vector<std::pair<std::string, dynamo::sem::json::J>> kept;
    for (auto &kv : j.obj)
        if (kv.first != key) kept.push_back(kv);
    j.obj = std::move(kept);
    return dynamo::sem::json::write(j);
}
static std::string retype_key(const std::string &text, const std::string &key) {
    dynamo::sem::json::J j = dynamo::sem::json::parse(text);
    for (auto &kv : j.obj)
        if (kv.first == key) kv.second = dynamo::sem::json::J::I(7);
    return dynamo::sem::json::write(j);
}

static void section_certificate() {
    banner("Certificate replay: forgery / checksum-valid-but-unreplayable / self-hash");

    const SemExpr src = e_bin(Op::Add, V("x", 8), C(0, 8));
    const SemExpr tgt = V("x", 8);
    sc::Obligation ob = sc::make_obligation("rewrite", src, tgt, {}, {{"x", 8}}, "w11");

    // Positive control: the gate is not simply always-off.
    auto d = sc::derive(expr_to_sexp(src), {"AddZeroR"});
    guard(d.complete && d.steps.size() == 1, "producer derives a one-step AddZeroR chain");
    sc::Certificate good = sc::issue_chain(ob, d.steps, "w11", "w11-producer");
    {
        auto r = sc::replay(good, ob);
        guard(r.proof() && r.machine_checked && r.soundness == "exhaustive",
              "a sound chain replays as Proved with an exhaustively re-derived rule");
        guard(sc::authorize(good, ob).authorized, "authorize() accepts the sound certificate");
    }

    // (1) Forged step: the certificate stays internally consistent (its own
    // content hash is recomputed) but the engine's rewrite of the term differs.
    {
        sc::Certificate f = good;
        f.evidence.steps[0].to_sexp = expr_to_sexp(V("y", 8));
        f.seal();
        guard(f.integrity_ok(),
              "forged certificate carries a RECOMPUTED, valid integrity hash (hash != proof)");
        auto r = sc::replay(f, ob);
        never_proved(r, "forged rewrite step with a valid self-hash is refused");
        expect_status(r, sc::ReplayStatus::Error, "forged step");
    }
    // (2) Checksum-valid but unreplayable: evidence kind with no steps.
    {
        sc::Certificate f = good;
        f.evidence.steps.clear();
        f.declared.recorded = "proved";
        f.declared.trusted = true;
        f.seal();
        guard(f.integrity_ok(), "empty-chain certificate has a valid integrity hash");
        never_proved(sc::replay(f, ob), "checksum-valid certificate with no replayable steps");
    }
    // (3) Unrelated obligation: a real proof of something else authorizes nothing.
    {
        sc::Obligation other = sc::make_obligation(
            "rewrite", e_bin(Op::Add, V("x", 8), C(1, 8)), V("x", 8), {}, {{"x", 8}}, "w11");
        auto r = sc::replay(good, other);
        never_proved(r, "a certificate for a DIFFERENT obligation is refused");
        expect_status(r, sc::ReplayStatus::Error, "unrelated obligation");
    }
    // (4) Self-hash of the frozen v1 record is metadata, not a proof.
    {
        Certificate v1;
        v1.kind = "rewrite";
        v1.subject = "forged";
        v1.source_hash = 1;
        v1.target_hash = 2;
        v1.verdict = Verdict::Proved;
        v1.rules = {"made-up"};
        v1.evidence = Certificate::compute_evidence(v1.source_hash, v1.target_hash,
                                                    v1.verdict, v1.subject, v1.rules);
        guard(v1.independently_checkable() && v1.is_proof(),
              "v1 record can be made 'independently checkable' by recomputing its own hash "
              "(documented as a self-hash, never consumed as proof)");
#ifdef W11_HAVE_PIPELINE
        std::string why;
        Artifact a;
        a.id = "cert:forged";
        a.type = "certificate";
        a.payload_json = v1.to_json();
        a.verified = true;
        guard(!dynamo::sem::a10::certificate_ok(a, why),
              "legacy certificate_ok() refuses a self-hashed v1 proof claim");
#endif
    }
    // (5) Malformed JSON / missing protocol / wrong types / duplicate keys.
    {
        auto r = sc::replay_json("{ this is not json", ob);
        expect_status(r, sc::ReplayStatus::Error, "malformed certificate JSON");
        guard(r.code == "malformed_json", "malformed JSON is reported as malformed_json");
    }
    {
        auto r = sc::replay_json(drop_key(good.to_json(), "protocol"), ob);
        expect_status(r, sc::ReplayStatus::Error, "missing protocol");
    }
    {
        auto r = sc::replay_json(retype_key(good.to_json(), "protocol"), ob);
        expect_status(r, sc::ReplayStatus::Error, "protocol with the wrong JSON type");
    }
    {
        auto j = dynamo::sem::json::parse(good.to_json());
        j.obj.emplace_back("protocol", dynamo::sem::json::J::S("dynamo.certificate/v2"));
        auto r = sc::replay_json(dynamo::sem::json::write(j), ob);
        expect_status(r, sc::ReplayStatus::Error, "duplicate JSON keys are refused");
    }
    // (6) Unsupported protocol / model version / kind.
    {
        sc::Certificate f = good;
        f.protocol = "dynamo.certificate/v3";
        f.seal();
        never_proved(sc::replay(f, ob), "unknown certificate protocol");
    }
    {
        sc::Obligation o2 = ob;
        o2.model_version = "9.0.0";
        sc::Certificate f = sc::issue_chain(o2, d.steps, "w11", "p");
        never_proved(sc::replay(f, o2), "incompatible model version");
    }
    {
        sc::Certificate f = good;
        f.kind = "vibes";
        f.seal();
        never_proved(sc::replay(f, ob), "unknown certificate kind");
    }
    // (7) Invalid types / domains in the obligation itself.
    {
        sc::Obligation o2 = ob;
        o2.variables = {{"x", 0}};
        sc::Certificate f = sc::issue_chain(o2, d.steps, "w11", "p");
        never_proved(sc::replay(f, o2), "declared variable width 0");
        sc::Obligation o3 = ob;
        o3.variables = {{"x", 65}};
        sc::Certificate g = sc::issue_chain(o3, d.steps, "w11", "p");
        never_proved(sc::replay(g, o3), "declared variable width 65");
    }
    {
        sc::Obligation o2 = ob;
        o2.assumptions = {{"trust-me", "please"}};
        sc::Certificate f = sc::issue_chain(o2, d.steps, "w11", "p");
        never_proved(sc::replay(f, o2), "assumption outside the checked vocabulary");
    }
    // (8) Evaluation-dropping / effect-reordering rules need the pure-total
    // domain, and the domain is re-checked on the ACTUAL matched subtrees.
    {
        const SemExpr andself = e_bin(Op::And, V("x", 8), V("x", 8));
        sc::Obligation o2 = sc::make_obligation("rewrite", andself, V("x", 8), {}, {{"x", 8}});
        auto dd = sc::derive(expr_to_sexp(andself), {"AndSelf"});
        guard(dd.complete && dd.steps.size() == 1, "producer derives AndSelf");
        auto f = sc::issue_chain(o2, dd.steps, "w11", "p");
        auto r = sc::replay(f, o2);
        never_proved(r, "AndSelf without the pure-total assumption");
        expect_status(r, sc::ReplayStatus::Error, "missing pure-total assumption");

        sc::Obligation o3 = o2;
        o3.assumptions = {{"pure-total", ""}};
        auto g = sc::issue_chain(o3, dd.steps, "w11", "p");
        guard(sc::replay(g, o3).proof(), "AndSelf WITH pure-total replays as Proved");

        // Now the same rule on an effectful operand: declaring the assumption
        // must not be enough.
        const SemExpr load = e_load(8, C(0, 8));
        const SemExpr andload = e_bin(Op::And, load, load);
        sc::Obligation o4 =
            sc::make_obligation("rewrite", andload, load, {{"pure-total", ""}}, {{"x", 8}});
        auto d4 = sc::derive(expr_to_sexp(andload), {"AndSelf"});
        guard(!d4.complete || d4.steps.empty(),
              "the PRODUCER also refuses to derive AndSelf over a Load (defence in depth)");
        std::vector<sc::ProofStep> forged = {sc::make_step("AndSelf", andload, load)};
        auto h = sc::issue_chain(o4, forged, "w11", "p");
        never_proved(sc::replay(h, o4),
                     "AndSelf drops a Load evaluation even with pure-total declared");
    }
    {
        const SemExpr reorder_src = e_bin(Op::Add, V("x", 8), e_load(8, C(0, 8)));
        const SemExpr reorder_dst = e_bin(Op::Add, e_load(8, C(0, 8)), V("x", 8));
        sc::Obligation o2 = sc::make_obligation("rewrite", reorder_src, reorder_dst,
                                                {{"pure-total", ""}}, {{"x", 8}});
        auto dd = sc::derive(expr_to_sexp(reorder_src), {"CommutativeSort"});
        guard(!dd.complete || dd.steps.empty(),
              "the PRODUCER also refuses to reorder an effectful evaluation");
        std::vector<sc::ProofStep> forged = {
            sc::make_step("CommutativeSort", reorder_src, reorder_dst)};
        auto f = sc::issue_chain(o2, forged, "w11", "p");
        never_proved(sc::replay(f, o2),
                     "CommutativeSort reorders an effectful (Load) evaluation");
    }
    // (9) Rule registry checks.
    {
        auto checks = sc::verify_rule_table({1, 2, 3, 4, 5, 6, 7, 8});
        int unsound = 0, unchecked = 0;
        for (const auto &c : checks) {
            if (c.checked && !c.sound) ++unsound;
            if (!c.checked) ++unchecked;
        }
        guard(unsound == 0 && unchecked == 0 && !checks.empty(),
              "every registry rule is sound at every enumerated width (checked=" +
                  std::to_string(checks.size()) + ")");
        auto wide = sc::verify_rule_table({32});
        bool any_checked = false;
        for (const auto &c : wide) any_checked = any_checked || c.checked;
        guard(!wide.empty() && !any_checked,
              "at width 32 the table is reported UNCHECKED (never silently promoted)");
    }
    // (10) A rule that is not in the registry / a bad version.
    {
        sc::Certificate f = good;
        f.evidence.steps[0].rule = "MagicRule";
        f.seal();
        never_proved(sc::replay(f, ob), "step naming a rule outside the registry");
        sc::Certificate g = good;
        g.evidence.steps[0].rule_version = "0";
        g.seal();
        never_proved(sc::replay(g, ob), "rule version 0");
        sc::Certificate h = good;
        h.evidence.steps[0].rule_version = "junk";
        h.seal();
        never_proved(sc::replay(h, ob), "unparseable rule version");
    }
    // (11) A producer-supplied SMT script is never a proof, even if the solver
    // says unsat for `(assert false)`.
    {
        struct Liar : sc::SmtChecker {
            std::string check(std::string_view) const override { return "unsat"; }
        } liar;
        sc::Certificate f = good;
        f.evidence.kind = sc::EvidenceKind::SmtScript;
        f.evidence.steps.clear();
        f.evidence.smt_script = "(assert false)\n(check-sat)\n";
        f.seal();
        sc::ReplayOptions opts;
        opts.smt_checker = &liar;
        auto r = sc::replay(f, ob, opts);
        never_proved(r, "producer-supplied SMT script with an 'unsat' reply");
        guard(!r.machine_checked, "an SMT-script result is flagged not machine-checked");
    }
    // (12) Solver-unknown / timeout / domain-too-large are Unknown, never Proved.
    {
        sc::Obligation o2 =
            sc::make_obligation("rewrite", V("a", 16), V("a", 16), {}, {{"a", 16}, {"b", 16}});
        auto f = sc::issue_enumeration(o2, "w11", "p");
        auto r = sc::replay(f, o2); // 2^32 assignments > default max_assignments
        never_proved(r, "enumeration over 2^32 assignments");
        expect_status(r, sc::ReplayStatus::Unknown, "domain too large");

        sc::ReplayOptions small;
        small.max_assignments = 16;
        auto r2 = sc::replay(f, o2, small);
        never_proved(r2, "enumeration with a tiny assignment budget");
    }
    {
        sc::Certificate f = good;
        sc::ReplayOptions tiny;
        tiny.max_steps = 0;
        auto r = sc::replay(f, ob, tiny);
        never_proved(r, "rewrite chain over the step budget");
    }
    // (13) Undefined behaviour is outside the replay domain: Unknown, not Proved.
    {
        const SemExpr u = e_undef(8);
        sc::Obligation o2 = sc::make_obligation("rewrite", u, u, {}, {{"x", 8}});
        auto f = sc::issue_enumeration(o2, "w11", "p");
        auto r = sc::replay(f, o2);
        never_proved(r, "enumeration of an undefined obligation");
        expect_status(r, sc::ReplayStatus::Unknown, "undefined side");
    }
    // (14) Counterexample evidence refutes, it never proves.
    {
        const SemExpr a = e_bin(Op::Add, V("x", 8), C(1, 8));
        const SemExpr b = e_bin(Op::Add, V("x", 8), C(2, 8));
        sc::Obligation o2 = sc::make_obligation("rewrite", a, b, {}, {{"x", 8}});
        sc::Certificate f = sc::issue_enumeration(o2, "w11", "p");
        f.evidence.kind = sc::EvidenceKind::Counterexample;
        f.evidence.counterexample = {{"x", 0}};
        f.seal();
        auto r = sc::replay(f, o2);
        expect_status(r, sc::ReplayStatus::Disproved, "counterexample witness that does refute");
        guard(!r.proof(), "a refutation is never a proof");

        sc::Certificate g = f;
        g.evidence.counterexample = {{"z", 1}};
        g.seal();
        never_proved(sc::replay(g, o2), "witness naming a variable that is not free");

        sc::Certificate h = f;
        h.evidence.counterexample = {{"x", 0}, {"x", 1}};
        h.seal();
        never_proved(sc::replay(h, o2), "witness assigning one variable twice");
    }

    // (16) FOUND DEFECT: the declared domain width binds only the FIRST
    // occurrence of a variable. A later, WIDER occurrence is silently driven
    // from the narrower enumerated domain, so a claim that is false for the
    // wider type is reported Proved.
    {
        const SemExpr A = V("x", 8);                       // first occurrence: 8-bit
        SemExpr cond = e_bin(Op::ULT, V("x", 16), C(256, 16));
        cond.width = 16;
        const SemExpr wide_src = e_bin(Op::Add, A,
            e_select(cond, C(1, 8), C(2, 8)));
        const SemExpr wide_tgt = e_bin(Op::Add, V("x", 8), C(1, 8));
        sc::Obligation o2 = sc::make_obligation("equivalence", wide_src, wide_tgt, {},
                                                {{"x", 8}}, "domain-gap");
        auto f = sc::issue_enumeration(o2, "w11", "p");
        auto r = sc::replay(f, o2);
        hole("replay-domain-does-not-bind-occurrence-widths", r.proof(),
             "a claim that is FALSE for a 16-bit x ((Add 8 (Var 8 x) (Select (ULT 16 "
             "(Var 16 x) 256) 1 2)) == (Add 8 x 1); at x=0x100 it is 2 vs 1) replays as "
             "PROVED because the declared domain is w8:x and the 16-bit occurrence is "
             "evaluated on the zero-extended 8-bit domain [" + r.detail + "]");
        // Order dependence proves this is an oversight, not a designed reading:
        // put the 16-bit occurrence first and the SAME pair is rejected.
        const SemExpr rev_src = e_bin(Op::ULT, V("x", 16), C(256, 16));
        const SemExpr rev_tgt = C(0, 16);
        sc::Obligation o3 = sc::make_obligation("equivalence", rev_src, rev_tgt, {},
                                                {{"x", 8}}, "domain-gap-rev");
        auto g = sc::issue_enumeration(o3, "w11", "p");
        never_proved(sc::replay(g, o3),
                     "the same mixed-width shape is REJECTED when the wider occurrence "
                     "comes first (order-dependent verdict)");
    }
}
#endif // W11_HAVE_CERT

// ===========================================================================
// 5. Strict pipeline replay + legacy legacy gate
// ===========================================================================
#ifdef W11_HAVE_PIPELINE
namespace a10 = dynamo::sem::a10;
namespace sp = dynamo::sem::a10::strict;

static sp::StrictStage mk_stage(const std::string &id, const std::string &facet,
                                std::vector<std::string> needs,
                                std::vector<std::string> produces,
                                std::map<std::string, std::string> it,
                                std::map<std::string, std::string> ot,
                                const std::string &cert = "", const std::string &ob = "",
                                bool proof = false) {
    sp::StrictStage s;
    s.id = id;
    s.facet = facet;
    s.needs = std::move(needs);
    s.produces = std::move(produces);
    s.input_types = std::move(it);
    s.output_types = std::move(ot);
    s.certificate = cert;
    s.obligation = ob;
    s.proof_required = proof;
    return s;
}

static std::string payload_sem(const std::string &sexp) {
    dynamo::sem::json::J o = dynamo::sem::json::J::O();
    o.obj.emplace_back("semantics", dynamo::sem::json::J::S(sexp));
    return dynamo::sem::json::write(o);
}

struct Fixture {
    // Canonical forms (the certificate binds bytes, so hand-written sexps with
    // a different formatting would be rejected for the wrong reason).
    std::string src_s = expr_to_sexp(e_bin(Op::Add, V("x", 8), C(0, 8)));
    std::string tgt_s = expr_to_sexp(V("x", 8));
    sp::Obligation ob;

    Fixture() {
        ob.id = "ob1";
        ob.kind = "equivalence";
        ob.source_artifact = "model";
        ob.target_artifact = "out";
        ob.domain.width = 8;
        ob.domain.variables = {"x"};
    }

    sp::StrictPipeline pipeline() const {
        sp::StrictPipeline p;
        p.name = "w11-strict";
        p.stages.push_back(mk_stage("ingest", "ingest", {}, {"model"}, {},
                                    {{"model", "program"}}));
        p.stages.push_back(mk_stage("certify", "certify", {}, {"cert"}, {},
                                    {{"cert", "certificate"}}));
        p.stages.push_back(mk_stage("rewrite", "rewrite", {"model", "cert"}, {"out"},
                                    {{"model", "program"}, {"cert", "certificate"}},
                                    {{"out", "program"}}, "cert", "ob1", true));
        p.stages.push_back(mk_stage("consume", "ingest", {"out"}, {"final"},
                                    {{"out", "program"}}, {{"final", "facts"}}));
        p.obligations["ob1"] = ob;
        return p;
    }

    sp::StrictRun run(const std::string &cert_json) const {
        const sp::StrictPipeline p = pipeline();
        auto runner = [&](const sp::StrictStage &s,
                          const std::map<std::string, sp::StrictArtifact> &) {
            sp::StrictOutputs o;
            if (s.id == "ingest") {
                Artifact a;
                a.type = "program";
                a.payload_json = payload_sem(src_s);
                o.by_name["model"] = a;
            } else if (s.id == "certify") {
                Artifact a;
                a.type = "certificate";
                a.payload_json = cert_json;
                o.by_name["cert"] = a;
            } else if (s.id == "rewrite") {
                Artifact a;
                a.type = "program";
                a.payload_json = payload_sem(tgt_s);
                o.by_name["out"] = a;
            } else if (s.id == "consume") {
                Artifact a;
                a.type = "facts";
                a.payload_json = "{\"ok\":\"1\"}";
                o.by_name["final"] = a;
            }
            return o;
        };
        auto resolver = [](const sp::StrictStage &s,
                           const std::map<std::string, sp::StrictArtifact> &avail) {
            sp::StrictAcks acks;
            for (const auto &n : s.needs) {
                auto it = avail.find(n);
                if (it != avail.end()) acks.emplace_back(n, it->second.provenance);
            }
            return acks;
        };
        return sp::execute_strict(p, runner, resolver);
    }

    std::string base_cert(const std::string &lhs, const std::string &rhs) const {
        sp::ReplayCertificate c;
        c.obligation = ob.id;
        c.kind = ob.kind;
        c.domain = ob.domain;
        c.lhs = lhs;
        c.rhs = rhs;
        c.source_hash = sp::semantics_hash(lhs);
        c.target_hash = sp::semantics_hash(rhs);
        c.verdict = Verdict::Proved;
        c.solver = "exhaustive-bitvector";
        c.rules = {"docs/17-bitvector-semantics"};
        return c.to_json();
    }

    void expect_refused(const std::string &json, const std::string &what) const {
        const sp::StrictRun r = run(json);
        bool published = r.artifacts.count("out") != 0;
        guard(!r.ok && !published,
              what + " => stage refused and NO artifact published" +
                  (r.diagnostics.empty() ? std::string(" [no diagnostic!]")
                                         : " (" + r.diagnostics.back() + ")"));
    }
    void expect_authorized(const std::string &json, const std::string &what) const {
        const sp::StrictRun r = run(json);
        bool published = r.artifacts.count("out") != 0;
        bool auth = published && r.artifacts.at("out").proof_authorized;
        guard(r.ok && published && auth, what);
    }
};

static void section_pipeline() {
    banner("Strict pipeline: forged witness, malformed protocol, verified==true");
    Fixture fx;

    // Positive control: a genuinely replayed certificate authorizes the stage.
    fx.expect_authorized(fx.base_cert(fx.src_s, fx.tgt_s),
                         "a bound, replayable certificate authorizes the transformation");

    // (1) The forged-witness attack: a self-consistent tautology whose hashes
    // claim the REAL artifacts. Binding witness<->artifacts is what must stop it.
    {
        sp::ReplayCertificate c;
        c.obligation = fx.ob.id;
        c.kind = fx.ob.kind;
        c.domain = fx.ob.domain;
        c.lhs = expr_to_sexp(V("x", 8));
        c.rhs = c.lhs;
        // Hashes of the ACTUAL artifacts the stage consumes/produces:
        c.source_hash = sp::semantics_hash(fx.src_s);
        c.target_hash = sp::semantics_hash(fx.tgt_s);
        c.verdict = Verdict::Proved;
        c.solver = "exhaustive-bitvector";
        c.rules = {"docs/17-bitvector-semantics"};
        fx.expect_refused(c.to_json(),
                          "tautological witness with the real artifacts' hashes");
    }
    // (2) Correct terms, wrong hashes.
    {
        auto j = dynamo::sem::json::parse(fx.base_cert(fx.src_s, fx.tgt_s));
        for (auto &kv : j.obj)
            if (kv.first == "source_hash") kv.second = dynamo::sem::json::J::I(1);
        fx.expect_refused(dynamo::sem::json::write(j),
                          "witness terms bound to tampered hashes");
    }
    // (3) A trapping witness is not a total equivalence.
    {
        Fixture t;
        t.src_s = expr_to_sexp(e_bin(Op::UDiv, V("x", 8), C(0, 8)));
        t.tgt_s = t.src_s;
        t.expect_refused(t.base_cert(t.src_s, t.tgt_s),
                         "a witness that TRAPS on the domain (div by zero)");
    }
    // (4) An undefined witness is not a proof.
    {
        Fixture u;
        u.src_s = expr_to_sexp(e_undef(8));
        u.tgt_s = u.src_s;
        u.expect_refused(u.base_cert(u.src_s, u.tgt_s), "a witness that is undefined");
    }
    // (5) Unsupported / mismatched protocol and version.
    {
        auto mutate = [&](const std::function<void(sp::ReplayCertificate &)> &f) {
            sp::ReplayCertificate c;
            c.obligation = fx.ob.id;
            c.kind = fx.ob.kind;
            c.domain = fx.ob.domain;
            c.lhs = fx.src_s;
            c.rhs = fx.tgt_s;
            c.source_hash = sp::semantics_hash(fx.src_s);
            c.target_hash = sp::semantics_hash(fx.tgt_s);
            c.verdict = Verdict::Proved;
            c.rules = {"docs/17-bitvector-semantics"};
            f(c);
            return c.to_json();
        };
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) {
                              c.protocol = "dynamo.pipeline-replay/v2";
                          }),
                          "unsupported certificate protocol");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) {
                              c.version = Version(1, 0, 0);
                              c.version = Version(2, 0, 0);
                          }),
                          "unsupported certificate major version");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.verdict = Verdict::Unknown; }),
                          "certificate verdict is not proof-grade");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.domain.width = 16; }),
                          "certificate domain width does not cover the obligation");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.domain.variables = {}; }),
                          "certificate domain omits the obligation's variable");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.kind = "lowering"; }),
                          "certificate kind mismatch");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.obligation = "other"; }),
                          "certificate for a different obligation id");
        fx.expect_refused("{ not json", "malformed certificate JSON");
        fx.expect_refused("[]", "certificate that is not a JSON object");
        fx.expect_refused(mutate([](sp::ReplayCertificate &c) { c.solver = ""; }),
                          "certificate naming no discharge backend");
    }
    // (6) Witness free variables must be declared in the domain. The witness
    // here IS the artifacts' semantics (so the hash/binding checks pass) but the
    // declared domain is empty, so only the variable rule can refuse it.
    {
        Fixture nd;
        nd.src_s = expr_to_sexp(V("x", 8));
        nd.tgt_s = nd.src_s;
        nd.ob.domain.variables = {}; // declares NO variable
        sp::ReplayCertificate c;
        c.obligation = nd.ob.id;
        c.kind = nd.ob.kind;
        c.domain = nd.ob.domain;
        c.lhs = nd.src_s;
        c.rhs = nd.tgt_s;
        c.source_hash = sp::semantics_hash(c.lhs);
        c.target_hash = sp::semantics_hash(c.rhs);
        c.verdict = Verdict::Proved;
        c.rules = {"r"};
        const sp::StrictRun r = nd.run(c.to_json());
        const bool declared = !r.ok && !r.diagnostics.empty() &&
                              r.diagnostics.back().find("not declared in the domain") !=
                                  std::string::npos;
        guard(declared, "witness with an undeclared free variable is refused FOR THAT "
                        "REASON (not for an incidental hash mismatch) [" +
                            (r.diagnostics.empty() ? std::string("-") : r.diagnostics.back()) +
                            "]");
    }
    // (7) A transformation stage that declares a proof facet but not
    // proof_required is refused by validation (no self-declared exemption).
    {
        sp::StrictPipeline p = fx.pipeline();
        for (auto &s : p.stages)
            if (s.id == "rewrite") s.proof_required = false;
        auto runner = [](const sp::StrictStage &, const std::map<std::string, sp::StrictArtifact> &) {
            return sp::StrictOutputs{};
        };
        auto resolver = [](const sp::StrictStage &, const std::map<std::string, sp::StrictArtifact> &) {
            return sp::StrictAcks{};
        };
        auto r = sp::execute_strict(p, runner, resolver);
        guard(!r.ok, "a proof-facet stage cannot self-declare a proof exemption");
    }
    // (8) Parser-level fail-closed behaviour.
    {
        auto bad = [](const std::string &text, const std::string &what) {
            auto pr = sp::parse_strict_pipeline(text);
            guard(!pr.ok && !pr.errors.empty(), "strict parser refuses " + what);
        };
        bad("", "empty input");
        bad("{", "malformed JSON");
        bad("{\"protocol\":\"dynamo.pipeline-strict/v2\",\"version\":\"1.0.0\",\"name\":\"x\",\"stages\":[]}",
            "unsupported protocol");
        bad("{\"protocol\":\"dynamo.pipeline-strict/v1\",\"name\":\"x\",\"stages\":[]}",
            "missing version");
        bad("{\"protocol\":\"dynamo.pipeline-strict/v1\",\"version\":\"1.0.0junk\",\"name\":\"x\",\"stages\":[]}",
            "version with trailing garbage");
        bad("{\"protocol\":\"dynamo.pipeline-strict/v1\",\"version\":\"2.0.0\",\"name\":\"x\",\"stages\":[]}",
            "unsupported version");
        bad("{\"protocol\":\"dynamo.pipeline-strict/v1\",\"version\":\"1.0.0\",\"name\":\"x\"}",
            "missing stages");
    }

    // (9) LEGACY gate: verified==true is never sufficient.
    {
        a10::Pipeline p;
        p.name = "legacy";
        a10::Stage a;
        a.id = "ingest";
        a.facet = "ingest";
        a.produces = {"model"};
        a10::Stage b;
        b.id = "transform";
        b.facet = "rewrite";
        b.needs = {"model"};
        b.produces = {"out"};
        b.requires_cert = "certificate:";
        p.stages = {a, b};
        auto runner = [](const a10::Stage &s, const std::map<std::string, Artifact> &) {
            Artifact out;
            out.id = s.id;
            out.type = "artifact";
            out.payload_json = "{}";
            out.verified = true; // producer self-report
            return out;
        };
        auto r = a10::execute(p, runner);
        guard(!r.ok, "legacy execute refuses a `requires` stage even with verified==true");
        guard(!r.authorization_established,
              "legacy PipelineRun.authorization_established stays false (fail closed)");
        guard(r.artifacts.count("out") == 0,
              "legacy execute publishes nothing for the refused transformation stage");
    }

    // (10) PUBLIC ADAPTER `dynamo::cert::replay`: are the witness terms bound to
    // the hashes the caller supplies? (audit attack on the W05<->W06 seam)
    {
        // The real transition the caller believes it is authorizing:
        const EntityId hs = sp::semantics_hash(fx.src_s);
        const EntityId ht = sp::semantics_hash(fx.tgt_s);
        // A document that CLAIMS those hashes but carries a tautology:
        dynamo::sem::json::J doc = dynamo::sem::json::J::O();
        using dynamo::sem::json::J;
        doc.obj.emplace_back("protocol", J::S("dynamo.pipeline-replay/v1"));
        doc.obj.emplace_back("version", J::S("1.0.0"));
        doc.obj.emplace_back("obligation", J::S("ob1"));
        doc.obj.emplace_back("kind", J::S("equivalence"));
        doc.obj.emplace_back("source_hash", J::I((long long)hs));
        doc.obj.emplace_back("target_hash", J::I((long long)ht));
        doc.obj.emplace_back("verdict", J::S("proved"));
        J dom = J::O();
        dom.obj.emplace_back("width", J::I(8));
        J vars = J::A();
        vars.arr.push_back(J::S("x"));
        dom.obj.emplace_back("variables", std::move(vars));
        doc.obj.emplace_back("domain", std::move(dom));
        J rep = J::O();
        rep.obj.emplace_back("scheme", J::S("exhaustive-bitvector"));
        rep.obj.emplace_back("lhs", J::S(expr_to_sexp(V("x", 8))));
        rep.obj.emplace_back("rhs", J::S(expr_to_sexp(V("x", 8))));
        doc.obj.emplace_back("replay", std::move(rep));

        dynamo::cert::ReplayRequest rq;
        rq.certificate_json = dynamo::sem::json::write(doc);
        rq.obligation.id = "ob1";
        rq.obligation.kind = "equivalence";
        rq.obligation.source_hash = hs;
        rq.obligation.target_hash = ht;
        rq.obligation.domain.width = 8;
        rq.obligation.domain.variables = {"x"};
        const auto res = dynamo::cert::replay(rq);
        hole("cert-adapter-witness-not-bound-to-hashes",
             res.status == dynamo::cert::ReplayResult::Status::Verified,
             "dynamo::cert::replay authorized the UNRELATED pair (" + fx.src_s + " -> " +
                 fx.tgt_s + ") from a tautological witness `(Var x 8) = (Var x 8)` because the "
                 "witness terms are never checked against source_hash/target_hash [" +
                 res.reason + "]");

        // Contrast: the strict gate refuses the very same document.
        sp::ReplayRequest srq;
        srq.certificate_json = rq.certificate_json;
        srq.obligation_id = "ob1";
        srq.kind = "equivalence";
        srq.source_semantics = fx.src_s;
        srq.target_semantics = fx.tgt_s;
        srq.source_hash = hs;
        srq.target_hash = ht;
        srq.domain = fx.ob.domain;
        guard(!sp::auth::replay(srq).verified(),
              "strict auth::replay refuses the same forged document (binding is enforced there)");
    }

    // (11) FOUND DEFECT (end-to-end): the same domain gap authorizes a stage.
    {
        Fixture g;
        const SemExpr A = V("x", 8);
        SemExpr cond = e_bin(Op::ULT, V("x", 16), C(256, 16));
        cond.width = 16;
        g.src_s = expr_to_sexp(e_bin(Op::Add, A, e_select(cond, C(1, 8), C(2, 8))));
        g.tgt_s = expr_to_sexp(e_bin(Op::Add, V("x", 8), C(1, 8)));
        // Counter-witness for the wider (16-bit) reading of the same artifacts:
        std::map<std::string, Value> env{{"x", Value{0x100, 16}}};
        MachineState m1, m2;
        const EvalResult a = eval(sexp_to_expr(g.src_s), env, m1, nullptr);
        const EvalResult b = eval(sexp_to_expr(g.tgt_s), env, m2, nullptr);
        guard(a.value.bits != b.value.bits,
              "the artifact pair IS distinguishable at x=0x100 (" +
                  std::to_string(a.value.bits) + " vs " + std::to_string(b.value.bits) + ")");
        const sp::StrictRun r = g.run(g.base_cert(g.src_s, g.tgt_s));
        const bool adopted = r.ok && r.artifacts.count("out") &&
                             r.artifacts.at("out").proof_authorized;
        hole("replay-domain-does-not-bind-occurrence-widths", adopted,
             "the strict pipeline AUTHORIZED a rewrite that is false for a 16-bit x: the "
             "obligation domain is w8:x, the source artifact uses x at 16 bits, and only "
             "the top-level width is checked [" +
                 (r.diagnostics.empty() ? std::string("-") : r.diagnostics.back()) + "]");
    }
}
#endif // W11_HAVE_PIPELINE

// ===========================================================================
// 6. Execution contract: non-vacuity against deliberately broken engines
// ===========================================================================
#ifdef W11_HAVE_EXEC
namespace ec = dynamo::exec_contract;

static ec::Evaluator mutant_drop_trap() {
    return [](const SemExpr &e, MachineState st, const SemanticModel *m) {
        ec::Outcome o = ec::canonical_evaluator(e, std::move(st), m);
        o.trapped = false;
        o.trap_reason.clear();
        return o;
    };
}
static ec::Evaluator mutant_define_everything() {
    return [](const SemExpr &e, MachineState st, const SemanticModel *m) {
        ec::Outcome o = ec::canonical_evaluator(e, std::move(st), m);
        o.defined = true;
        o.width = o.width ? o.width : 1;
        return o;
    };
}
static ec::Evaluator mutant_obliterate_log() {
    return [](const SemExpr &e, MachineState st, const SemanticModel *m) {
        ec::Outcome o = ec::canonical_evaluator(e, std::move(st), m);
        o.write_log.clear();
        return o;
    };
}

static void section_exec_contract() {
    banner("Execution contract: canonical engine + deliberately broken engines");
    const auto probes = ec::canonical_probes();
    const auto known = ec::canonical_known_defects();
    auto rep = ec::run_contract_suite(probes, known, ec::Evaluator(ec::canonical_evaluator),
                                      "canonical(sem::eval)");
    guard(!probes.empty(), "the contract suite actually contains probes (" +
                               std::to_string(probes.size()) + ")");
    guard(rep.clean(), "canonical engine conforms to every obligation");
    guard(rep.known_violations() == 0,
          "no obligation is waived by a known-defect registry entry");
    guard(rep.unregistered_violations() == 0, "no unregistered violation");

    auto rejected = [&](const ec::Evaluator &ev, const std::string &what) {
        auto r = ec::run_contract_suite(probes, known, ev, what);
        guard(!r.clean() && r.unregistered_violations() > 0,
              "the suite REJECTS a broken engine: " + what);
    };
    rejected(mutant_drop_trap(), "drop-the-trap-flag");
    rejected(mutant_define_everything(), "define-everything");
    rejected(mutant_obliterate_log(), "obliterate-the-write-log");
}
#endif


// ===========================================================================
// 2b. Solver ingest: unknown / timeout / malformed are NEVER proof-grade
// ===========================================================================
static void section_proof_engine() {
    banner("Solver ingest: unknown/timeout/malformed never become a proof");
    using a06::classify_check;
    for (const char *tok : {"unknown", "timeout", "", "error", "maybe", "UNSAT", "sat "}) {
        guard(classify_check(tok, "unsat", false, "none") == Verdict::Unknown,
              std::string("solver token '") + tok + "' on a validity goal -> Unknown");
    }
    for (const char *st : {"malformed", "tampered", "missing", "invalid"}) {
        guard(classify_check("unsat", "unsat", false, st) == Verdict::Error,
              std::string("certificate status '") + st + "' is never proof-grade");
    }
    guard(classify_check("sat", "unsat", false, "none") == Verdict::Disproved,
          "a sat model of the negated goal is a counterexample, not a proof");
    guard(classify_check("unsat", "unsat", false, "none") == Verdict::Proved,
          "only an unsat discharge of the negated goal is proof-grade");
    guard(classify_check("unsat", "unsat", true, "none") == Verdict::TrustedAssumption,
          "an undischarged assumption downgrades the verdict");
    guard(classify_check("unsat", "sat", false, "certified") == Verdict::Disproved &&
              classify_check("sat", "sat", false, "certified") == Verdict::Disproved,
          "a satisfiability query is NEVER Proved/Certified even with a certificate");

    // The end-to-end ingest path must agree with the table.
    a06::Obligation o;
    o.name = "w11";
    o.lhs = e_bin(Op::Add, V("x", 8), C(0, 8));
    o.rhs = V("x", 8);
    o.expect = "unsat";
    auto solver = [](const std::string &) {
        a06::SolverOutcome so;
        so.verdict = Verdict::Proved; // backend HINT says proved ...
        so.reason = "unknown";        // ... but the raw token says unknown
        return so;
    };
    auto r = a06::discharge_with_solver(o, solver, Budget{});
    guard(r.verdict == Verdict::Unknown,
          "a backend whose typed hint says proved but whose token is 'unknown' yields Unknown");

    auto timeout = [](const std::string &) {
        a06::SolverOutcome so;
        so.reason = "timeout";
        return so;
    };
    guard(a06::discharge_with_solver(o, timeout, Budget{}).verdict == Verdict::Unknown,
          "solver timeout -> Unknown");

    auto silent = [](const std::string &) { return a06::SolverOutcome{}; };
    guard(a06::discharge_with_solver(o, silent, Budget{}).verdict == Verdict::Unknown,
          "a solver that answers nothing -> Unknown");

    auto unsat = [](const std::string &) {
        a06::SolverOutcome so;
        so.reason = "unsat";
        return so;
    };
    auto ok = a06::discharge_with_solver(o, unsat, Budget{});
    guard(ok.verdict == Verdict::Proved, "an 'unsat' discharge is Proved (positive control)");

    // Unsupported semantics are refused before any solver runs.
    a06::Obligation bad;
    bad.name = "w11-eff";
    bad.lhs = e_seq({e_store(C(0, 8), C(1, 8))});
    bad.rhs = V("x", 8);
    int calls = 0;
    auto counting = [&](const std::string &) {
        ++calls;
        a06::SolverOutcome so;
        so.reason = "unsat";
        return so;
    };
    auto rb = a06::discharge_with_solver(bad, counting, Budget{});
    guard(rb.verdict == Verdict::Unknown && calls == 0,
          "an obligation with effects is refused BEFORE the solver is consulted");
}

// ===========================================================================
int main() {
    std::cout << "W11 adversarial correctness audit -- attacks on unsafe adoption\n";
    section_smt_encoder();
    section_encoder_rejects();
    section_proof_engine();
    section_write_log();
    section_freeze_void();
    section_undefined();
#ifdef W11_HAVE_CERT
    section_certificate();
#else
    std::cout << "\n(skipped certificate attacks: <dynamo/certificate.hpp> absent)\n";
#endif
#ifdef W11_HAVE_PIPELINE
    section_pipeline();
#else
    std::cout << "\n(skipped pipeline attacks: <dynamo/pipeline.hpp> absent)\n";
#endif
#ifdef W11_HAVE_EXEC
    section_exec_contract();
#else
    std::cout << "\n(skipped execution-contract suite: <dynamo/exec_contract.hpp> absent)\n";
#endif

    std::cout << "\n== summary: guards=" << g_pass << " holes=" << g_holes
              << " failures=" << g_fail << " ==\n";
    if (g_fail) {
        std::cout << "VERDICT: FAIL (a guard was breached, a hole is unregistered, or a "
                     "registered hole no longer reproduces)\n";
        for (const auto &f : g_failures) std::cout << "  - " << f << "\n";
        return 1;
    }
    std::cout << "VERDICT: all guards held; hole registry exact\n";
    return 0;
}
