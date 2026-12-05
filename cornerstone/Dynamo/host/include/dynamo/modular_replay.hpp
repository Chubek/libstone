#pragma once

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dynamo::sem::modular {

inline constexpr unsigned kMaxDomainVars = 4;
inline constexpr unsigned kMaxPolynomialWork = 65536;
inline constexpr unsigned kMaxPolynomialTerms = 512;
inline constexpr unsigned kMaxPolynomialDegree = 16;
inline constexpr unsigned kMaxPolynomialDepth = 128;

// Equal coefficients prove equality over Z/(2^width). Unequal coefficients
// alone do not refute equality as functions over that ring.
using Powers = std::array<unsigned, kMaxDomainVars>;
using Polynomial = std::map<Powers, std::uint64_t>;

struct PolynomialReplay {
  unsigned width;
  const std::vector<std::string> &variables;
  unsigned remaining = kMaxPolynomialWork;
  std::string error{};
  std::string error_code{};

  bool refuse(const char *reason, const char *code = "unsupported") {
    error = reason;
    error_code = code;
    return false;
  }

  bool add(Polynomial &out, const Powers &key, std::uint64_t value) {
    if (!remaining) return refuse("polynomial work limit exceeded", "budget_exhausted");
    --remaining;
    auto &coefficient = out[key];
    coefficient = (coefficient + value) & mask_of(width);
    if (!coefficient) out.erase(key);
    return out.size() <= kMaxPolynomialTerms ||
           refuse("polynomial term limit exceeded", "budget_exhausted");
  }

  bool expand(const SemExpr &e, Polynomial &out, unsigned depth = 0) {
    if (depth > kMaxPolynomialDepth)
      return refuse("polynomial expansion limit exceeded", "budget_exhausted");
    if (!remaining)
      return refuse("polynomial work limit exceeded", "budget_exhausted");
    --remaining;
    if (width == 0 || width > 64 || variables.size() > kMaxDomainVars)
      return refuse("unsupported polynomial domain");
    if (e.width != width) return refuse("mixed polynomial widths");
    if (e.op == Op::Const && e.args.empty())
      return add(out, {}, static_cast<std::uint64_t>(e.imm));
    if (e.op == Op::Var && e.args.empty()) {
      auto it = std::find(variables.begin(), variables.end(), e.name);
      if (it == variables.end()) return refuse("undeclared polynomial variable");
      Powers key{};
      key.at(it - variables.begin()) = 1;
      return add(out, key, 1);
    }
    if (e.args.size() != 2 || (e.op != Op::Add && e.op != Op::Sub && e.op != Op::Mul))
      return refuse("unsupported polynomial operation");

    Polynomial left, right;
    if (!expand(e.args[0], left, depth + 1) || !expand(e.args[1], right, depth + 1))
      return false;
    if (e.op != Op::Mul) {
      out = std::move(left);
      for (const auto &[key, value] : right)
        if (!add(out, key, e.op == Op::Sub ? -value : value)) return false;
      return true;
    }
    for (const auto &[a, x] : left) {
      for (const auto &[b, y] : right) {
        Powers product{};
        unsigned degree = 0;
        for (unsigned i = 0; i < kMaxDomainVars; ++i) {
          product[i] = a[i] + b[i];
          degree += product[i];
        }
        if (degree > kMaxPolynomialDegree)
          return refuse("polynomial degree limit exceeded", "budget_exhausted");
        if (!add(out, product, x * y)) return false;
      }
    }
    return true;
  }
};

} // namespace dynamo::sem::modular
