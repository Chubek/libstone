#pragma once
#include "solver.hpp"
#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace smtlib2::bv_solver::detail {
/// @implstring Internal bounded bit-blasting into Boolean Core terms. Each
/// gate has a fresh variable constrained in both directions. Words are vectors
/// of bits, so a single gate layer is width-generic: the barrel shifter folds
/// every shift-amount bit whose 2^k distance meets or exceeds the word width
/// into one overflow mux, which keeps shifts correct at arbitrary widths (the
/// former `k >= 7` shortcut assumed widths <= 128). The existing bounded
/// Boolean DPLL decides the resulting formula; callers must validate projected
/// SAT models against the original BV source. Unsupported gates and exhausted
/// construction/search budgets return unknown, never unsat. Optional
/// certificates certify the resulting CNF, not the source-to-CNF translation.
class BitBlast {
public:
    using Bit = int; // 1/-1 are constant true/false; others are signed gate IDs.
    using Word = std::vector<Bit>; // least significant bit first

    explicit BitBlast(sat_detail::WorkBudget& budget) : work_(budget) {}
    bool ok() const { return ok_; }
    Bit input(const std::string& name, unsigned bit) {
        const auto key = std::make_pair(name, bit);
        const auto found = inputs_.find(key);
        if (found != inputs_.end()) return found->second;
        const auto b = fresh();
        if (b) inputs_.emplace(key, b);
        return b;
    }
    Bit land(Bit a, Bit b) {
        if (!a || !b) return fail();
        if (a == -1 || b == -1 || a == -b) return -1;
        if (a == 1) return b;
        if (b == 1 || a == b) return a;
        return gate("and", {a, b});
    }
    Bit lor(Bit a, Bit b) { return -land(-a, -b); }
    Bit lxor(Bit a, Bit b) {
        if (!a || !b) return fail();
        if (a == b) return -1;
        if (a == -b) return 1;
        if (a == -1) return b;
        if (b == -1) return a;
        if (a == 1) return -b;
        if (b == 1) return -a;
        return gate("xor", {a, b});
    }
    Bit mux(Bit c, Bit t, Bit f) {
        if (!c || !t || !f) return fail();
        if (c == 1) return t;
        if (c == -1) return f;
        if (t == f) return t;
        return gate("ite", {c, t, f});
    }
    Word choose(Bit c, const Word& t, const Word& f) {
        Word out;
        for (std::size_t i = 0; i < t.size(); ++i) out.push_back(mux(c, t[i], f[i]));
        return out;
    }
    Word invert(Word a) { for (auto& b : a) b = -b; return a; }
    Word add(const Word& a, const Word& b, Bit carry = -1) {
        Word out;
        for (std::size_t i = 0; i < a.size(); ++i) {
            const auto x = lxor(a[i], b[i]);
            out.push_back(lxor(x, carry));
            carry = lor(land(a[i], b[i]), land(x, carry));
        }
        return out;
    }
    Word neg(const Word& a) { return add(invert(a), Word(a.size(), -1), 1); }
    Bit equal(const Word& a, const Word& b) {
        Bit out = 1;
        for (std::size_t i = 0; i < a.size(); ++i) out = land(out, -lxor(a[i], b[i]));
        return out;
    }
    Bit less(const Word& a, const Word& b) {
        Bit out = -1;
        for (std::size_t i = 0; i < a.size(); ++i)
            out = mux(lxor(a[i], b[i]), b[i], out);
        return out;
    }
    Word multiply(const Word& a, const Word& b) {
        Word out(a.size(), -1);
        for (std::size_t j = 0; j < b.size(); ++j) {
            Word row(a.size(), -1);
            for (std::size_t i = j; i < a.size(); ++i) row[i] = land(a[i-j], b[j]);
            out = add(out, row);
        }
        return out;
    }
    Word shift(Word a, const Word& amount, bool left, bool arithmetic) {
        const std::size_t w = a.size();
        const Bit fill = arithmetic ? a.back() : -1;
        std::size_t k = 0;
        // Barrel-shifter stages: amount bit k contributes a shift of 2^k. The
        // old `k >= 7` shortcut assumed widths <= 128; for an arbitrary width a
        // distance 2^k can still be < w for k > 7 and must be applied as a real
        // stage. Once 2^k >= w every source bit is shifted out, so that bit and
        // all higher ones fold into a single overflow mux to the all-fill word.
        for (; k < amount.size(); ++k) {
            if (k >= 63) break;                       // 2^k exceeds any feasible width; avoid shift UB
            const std::size_t distance = std::size_t{1} << k;
            if (distance >= w) break;                 // this and every higher distance clears the word
            Word shifted(w, fill);
            for (std::size_t i = 0; i < w; ++i) {
                if (left) { if (i >= distance) shifted[i] = a[i - distance]; }
                else      { if (i + distance < w) shifted[i] = a[i + distance]; }
            }
            a = choose(amount[k], shifted, a);
        }
        Bit overflow = -1;
        for (; k < amount.size(); ++k) overflow = lor(overflow, amount[k]);
        a = choose(overflow, Word(w, fill), a);
        return a;
    }
    std::pair<Word, Word> divide(const Word& a, const Word& b) {
        // One extra bit preserves the carry during restoring division.
        Word rem(a.size()+1, -1), divisor = b, quotient(a.size(), -1);
        divisor.push_back(-1);
        for (std::size_t i = a.size(); i-- > 0;) {
            for (std::size_t j = rem.size()-1; j > 0; --j) rem[j] = rem[j-1];
            rem[0] = a[i];
            const auto ge = -less(rem, divisor);
            rem = choose(ge, add(rem, invert(divisor), 1), rem);
            quotient[i] = ge;
        }
        rem.pop_back();
        return {quotient, rem};
    }
    void root(Bit bit) { roots_.push_back(expr(bit)); }
    SolveResult solve() {
        if (!ok_) return {};
        SatLimits limits;
        limits.max_work = work_.remaining / 2;
        if (!work_.spend(limits.max_work)) return {};
        return BoolSolver(variables_.size(), limits).check(variables_, roots_);
    }
    CertifiedBoolResult certify(std::size_t proof_work) {
        if (!ok_) return {};
        SatLimits limits;
        limits.max_work = work_.remaining / 2;
        if (!work_.spend(limits.max_work)) return {};
        return BoolSolver(variables_.size(), limits).check_certified(variables_, roots_, proof_work);
    }
    const std::map<std::pair<std::string, unsigned>, Bit>& inputs() const { return inputs_; }
    static std::string name(Bit id) { return "bv$" + std::to_string(id); }
private:
    Bit fail() { ok_ = false; return 0; }
    bool spend() { if (!work_.spend()) { ok_ = false; return false; } return true; }
    Bit fresh() {
        if (!spend() || variables_.size() >= 65535) return fail();
        const auto id = static_cast<Bit>(variables_.size() + 2);
        variables_.push_back(name(id));
        return id;
    }
    static SExpr atom(std::string text) { SExpr e; e.atom = std::move(text); return e; }
    static SExpr list(std::vector<SExpr> children) {
        SExpr e; e.is_list = true; e.children = std::move(children); return e;
    }
    static SExpr expr(Bit b) {
        if (b == 1 || b == -1) return atom(b == 1 ? "true" : "false");
        auto value = atom(name(b < 0 ? -b : b));
        return b < 0 ? list({atom("not"), std::move(value)}) : value;
    }
    Bit gate(const char* op, const std::vector<Bit>& args) {
        const auto z = fresh();
        if (!z) return 0;
        std::vector<SExpr> application{atom(op)};
        for (auto a : args) application.push_back(expr(a));
        roots_.push_back(list({atom("="), expr(z), list(std::move(application))}));
        return z;
    }
    sat_detail::WorkBudget& work_;
    bool ok_ = true;
    std::vector<std::string> variables_;
    std::vector<SExpr> roots_;
    std::map<std::pair<std::string, unsigned>, Bit> inputs_;
};
} // namespace smtlib2::bv_solver::detail
