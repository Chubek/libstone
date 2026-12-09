#pragma once
#include "solver.hpp"
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <map>
#include <tuple>
#include <string>
#include <utility>
#include <vector>

namespace smtlib2::bv_solver::detail {
/// @implstring Internal bounded bit-blasting directly into definitional CNF.
/// Each distinct gate has one variable constrained in both directions. Words are vectors
/// of bits, so a single gate layer is width-generic: the barrel shifter folds
/// every shift-amount bit whose 2^k distance meets or exceeds the word width
/// into one overflow mux, which keeps shifts correct at arbitrary widths (the
/// former `k >= 7` shortcut assumed widths <= 128). Bounded deterministic
/// CDCL decides the resulting formula; callers must validate projected
/// SAT models against the original BV source. Unsupported gates and exhausted
/// construction/search budgets return unknown, never unsat. Optional
/// certificates certify the resulting CNF, not the source-to-CNF translation.
class BitBlast {
public:
    using Bit = int; // 1/-1 are constant true/false; others are signed gate IDs.
    using Word = std::vector<Bit>; // least significant bit first

    explicit BitBlast(sat_detail::WorkBudget& budget, SatLimits limits = {})
        : work_(budget), limits_(limits) {}
    bool ok() const { return reason_ == nullptr; }
    const char* reason() const { return reason_ ? reason_ : "BV work limit"; }
    std::size_t variables() const { return last_bit_ - 1; }
    static std::size_t index(Bit bit) { return static_cast<std::size_t>(bit - 1); }
    std::size_t gates() const { return gates_.size(); }
    std::size_t literals() const { return literals_; }
    bool named(Bit bit) const { return bit != truth_; }
    bool spend(std::size_t amount = 1) {
        if (ok() && !work_.spend(amount)) fail("BV work limit");
        return ok();
    }
    Bit input(const std::string& name, unsigned bit) {
        if (!spend()) return 0;
        const auto key = std::make_pair(name, bit);
        const auto found = inputs_.find(key);
        if (found != inputs_.end()) return found->second;
        const auto b = fresh();
        if (b) inputs_.emplace(key, b);
        return b;
    }
    Bit land(Bit a, Bit b) {
        if (!spend()) return 0;
        if (!a || !b) return fail("invalid BV circuit");
        if (a == -1 || b == -1 || a == -b) return -1;
        if (a == 1) return b;
        if (b == 1 || a == b) return a;
        if (a > b) std::swap(a, b);
        return gate(Kind::land, a, b);
    }
    Bit lor(Bit a, Bit b) { return -land(-a, -b); }
    Bit lxor(Bit a, Bit b) {
        if (!spend()) return 0;
        if (!a || !b) return fail("invalid BV circuit");
        if (a == b) return -1;
        if (a == -b) return 1;
        if (a == -1) return b;
        if (b == -1) return a;
        if (a == 1) return -b;
        if (b == 1) return -a;
        const bool negate = (a < 0) != (b < 0);
        if (a < 0) a = -a;
        if (b < 0) b = -b;
        if (a > b) std::swap(a, b);
        const auto z = gate(Kind::lxor, a, b);
        return negate ? -z : z;
    }
    Bit mux(Bit c, Bit t, Bit f) {
        if (!spend()) return 0;
        if (!c || !t || !f) return fail("invalid BV circuit");
        if (c < 0) { c = -c; std::swap(t, f); }
        if (c == 1 || t == f) return t;
        if (t == 1 || t == c) return lor(c, f);
        if (t == -1 || t == -c) return land(-c, f);
        if (f == 1 || f == -c) return lor(-c, t);
        if (f == -1 || f == c) return land(c, t);
        if (t == -f) return lxor(c, f);
        return gate(Kind::mux, c, t, f);
    }
    Word choose(Bit c, const Word& t, const Word& f) {
        Word out(t.size());
        for (std::size_t i = 0; i < t.size() && ok(); ++i) out[i] = mux(c, t[i], f[i]);
        return out;
    }
    Word invert(Word a) { for (auto& b : a) b = -b; return a; }
    Word add(const Word& a, const Word& b, Bit carry = -1) {
        Word out(a.size());
        for (std::size_t i = 0; i < a.size() && ok(); ++i) {
            const auto x = lxor(a[i], b[i]);
            out[i] = lxor(x, carry);
            // Different inputs propagate carry; equal inputs generate their bit.
            if (i + 1 < a.size()) carry = mux(x, carry, a[i]);
        }
        return out;
    }
    Word neg(const Word& a) { return add(invert(a), Word(a.size(), -1), 1); }
    Bit equal(const Word& a, const Word& b) {
        // When testing whether a widened result fits after truncation and
        // sign-extension, the shared low bits cost no gates. Only the high
        // bits need to be compared with the narrow sign bit.
        Bit out = 1;
        for (std::size_t i = 0; i < a.size() && out != -1 && ok(); ++i)
            out = land(out, -lxor(a[i], b[i]));
        return out;
    }
    Bit less(const Word& a, const Word& b) {
        Bit out = -1;
        for (std::size_t i = 0; i < a.size() && ok(); ++i)
            out = mux(lxor(a[i], b[i]), b[i], out);
        return out;
    }
    Word multiply(const Word& a, const Word& b) {
        if (b < a) return multiply_ordered(b, a);
        return multiply_ordered(a, b);
    }
private:
    Word multiply_ordered(const Word& a, const Word& b) {
        // Nullary definitions expanded by Session can repeat an entire
        // product. The gate cache shares CNF; this word cache also avoids
        // regrouping and recompressing the same partial products.
        auto key = std::make_pair(a, b);
        const auto found = products_.find(key);
        if (found != products_.end()) return found->second;
        const auto width = a.size();
        const bool square = a == b;
        std::vector<Word> columns(width);
        Word lo(width, -1), hi(width, -1);
        // Accumulate partial products by weight. In a square, off-diagonal
        // products occur twice at weight i+j; put one copy at weight i+j+1.
        for (std::size_t j = 0; j < width && ok(); ++j) {
            if (b[j] == -1) continue;
            for (std::size_t i = square ? j : 0; i + j < width && ok(); ++i) {
                const auto k = i + j + (square && i != j);
                if (k == width) break; // discarded modulo 2^width
                const auto p = land(a[i], b[j]);
                if (p && p != -1) columns[k].push_back(p);
            }
        }
        // A full adder preserves x+y+z = sum + 2*carry. Compress each
        // column to two bits, then use one carry-propagating addition.
        for (std::size_t k = 0; k < width && ok(); ++k) {
            auto& bits = columns[k];
            while (bits.size() > 2 && ok()) {
                const auto x = bits.back(); bits.pop_back();
                const auto y = bits.back(); bits.pop_back();
                const auto z = bits.back(); bits.pop_back();
                const auto xy = lxor(x, y);
                const auto sum = lxor(xy, z);
                if (sum && sum != -1) bits.push_back(sum);
                if (k + 1 < width) {
                    const auto carry = mux(xy, z, x);
                    if (carry && carry != -1) columns[k + 1].push_back(carry);
                }
            }
            if (!bits.empty()) lo[k] = bits[0];
            if (bits.size() > 1) hi[k] = bits[1];
        }
        auto result = add(lo, hi);
        if (ok()) products_.emplace(std::move(key), result);
        return result;
    }
public:
    Word shift(Word a, const Word& amount, bool left, bool arithmetic) {
        const std::size_t w = a.size();
        const Bit fill = arithmetic ? a.back() : -1;
        std::size_t k = 0;
        // Barrel-shifter stages: amount bit k contributes a shift of 2^k. The
        // old `k >= 7` shortcut assumed widths <= 128; for an arbitrary width a
        // distance 2^k can still be < w for k > 7 and must be applied as a real
        // stage. Once 2^k >= w every source bit is shifted out, so that bit and
        // all higher ones fold into a single overflow mux to the all-fill word.
        for (; k < amount.size() && ok(); ++k) {
            if (k >= std::numeric_limits<std::size_t>::digits) break;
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
        for (; k < amount.size() && ok(); ++k) overflow = lor(overflow, amount[k]);
        a = choose(overflow, Word(w, fill), a);
        return a;
    }
    std::pair<Word, Word> divide(const Word& a, const Word& b) {
        // One extra bit preserves the carry during restoring division.
        Word rem(a.size()+1, -1), divisor = b, quotient(a.size(), -1);
        divisor.push_back(-1);
        for (std::size_t i = a.size(); ok() && i-- > 0;) {
            for (std::size_t j = rem.size()-1; j > 0; --j) rem[j] = rem[j-1];
            rem[0] = a[i];
            const auto ge = -less(rem, divisor);
            rem = choose(ge, add(rem, invert(divisor), 1), rem);
            quotient[i] = ge;
        }
        rem.pop_back();
        return {quotient, rem};
    }
    void root(Bit bit) {
        if (!ok()) return;
        if (!bit) { fail("invalid BV circuit"); return; }
        // Encode even constant roots as units so the same clauses can be
        // checked by the independent proof checker (which rejects empties).
        if ((bit == 1 || bit == -1) && !truth_) {
            truth_ = fresh();
            if (!truth_) return;
            clause({truth_});
        }
        clause({bit == 1 ? truth_ : bit == -1 ? -truth_ : bit});
    }
    CheckResult solve(std::vector<signed char>& values) {
        if (!ok()) return CheckResult::unknown;
        const auto allowance = std::min(work_.remaining, limits_.max_work);
        sat_detail::WorkBudget search{allowance};
        const auto status = sat_detail::cdcl_search(clauses_, variables(), search, values);
        work_.spend(allowance - search.remaining);
        return status;
    }
    CertifiedBoolResult certify(std::size_t proof_work, std::vector<signed char>& values) {
        CertifiedBoolResult out;
        out.result.status = solve(values);
        if (out.result.status != CheckResult::unsat || !proof_work) return out;
        auto proof = sat_detail::Cnf::certificate_ex_cnf(variables(), clauses_, proof_work);
        if (proof && check_unsat_certificate(variables(), clauses_, *proof, proof_work)) {
            out.variables = variables();
            out.clauses = std::move(clauses_);
            out.certificate = std::move(proof);
        }
        return out;
    }
    const std::map<std::pair<std::string, unsigned>, Bit>& inputs() const { return inputs_; }
    static std::string name(Bit id) { return "bv$" + std::to_string(id); }
private:
    enum class Kind { land, lxor, mux };
    Bit fail(const char* reason) { if (ok()) reason_ = reason; return 0; }
    Bit fresh() {
        // Bit 1 is reserved for symbolic constants; CNF indices start at 1.
        if (variables() >= limits_.max_cnf_variables || last_bit_ == std::numeric_limits<Bit>::max())
            return fail("BV CNF variable limit");
        return spend() ? ++last_bit_ : 0;
    }
    void clause(std::initializer_list<Bit> lits) {
        if (!ok()) return;
        if (lits.size() > limits_.max_cnf_literals - literals_) {
            fail("BV CNF literal limit");
            return;
        }
        if (!spend(1 + lits.size())) return;
        auto& encoded = clauses_.emplace_back();
        encoded.reserve(lits.size());
        for (const auto lit : lits) encoded.push_back(lit > 0 ? lit - 1 : lit + 1);
        literals_ += lits.size();
    }
    Bit gate(Kind op, Bit a, Bit b, Bit c = 0) {
        const auto key = std::make_tuple(op, a, b, c);
        const auto found = gates_.find(key);
        if (found != gates_.end()) return found->second;
        if (gates_.size() >= limits_.max_bv_gates) return fail("BV gate limit");
        const auto z = fresh();
        if (!z) return 0;
        switch (op) {
        case Kind::land:
            clause({-z, a}); clause({-z, b}); clause({z, -a, -b}); break;
        case Kind::lxor:
            clause({-z, a, b}); clause({-z, -a, -b});
            clause({z, -a, b}); clause({z, a, -b}); break;
        case Kind::mux:
            clause({-a, -b, z}); clause({-a, b, -z});
            clause({a, -c, z}); clause({a, c, -z}); break;
        }
        if (!ok()) return 0;
        gates_.emplace(key, z);
        return z;
    }
    sat_detail::WorkBudget& work_;
    SatLimits limits_;
    const char* reason_ = nullptr;
    std::size_t literals_ = 0;
    Bit last_bit_ = 1, truth_ = 0;
    std::map<std::tuple<Kind, Bit, Bit, Bit>, Bit> gates_;
    std::map<std::pair<Word, Word>, Word> products_;
    std::vector<std::vector<int>> clauses_;
    std::map<std::pair<std::string, unsigned>, Bit> inputs_;
};
} // namespace smtlib2::bv_solver::detail
