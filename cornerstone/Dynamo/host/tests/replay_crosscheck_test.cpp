// W04 -- P0 item 4: cross-check symbolic replay against exhaustive small
// domains, forcing each scheme on identical terms.
//
// The three replay schemes in `a10::strict::auth::replay` are:
//   exhaustive-bitvector  -- enumerate every assignment of the declared domain
//   modular-affine-v1     -- coefficients over Z/(2^width), linear terms only
//   modular-polynomial-v1 -- monomial expansion, degree <= 16
// `ReplayCertificate::scheme` is the additive forcing hook: Scheme::Auto is the
// historical dispatcher, anything else emits that exact scheme.
//
// Every case asserts that a scheme which *can* decide agrees with the others and
// with exhaustive enumeration, and that a scheme which cannot decide REFUSES
// instead of guessing. Budget exhaustion and an over-large domain are `Unknown`
// -- never `Verified` (docs/06-verification.md 6.2).
//
// Build:  c++ -std=c++20 -O1 -Wall -Wextra -I host/include
//             host/tests/replay_crosscheck_test.cpp -o replay_crosscheck_test
#include <dynamo/pipeline.hpp>

#include <algorithm>
#include <array>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace dynamo::sem;
namespace sp = dynamo::sem::a10::strict;
namespace auth = dynamo::sem::a10::strict::auth;

static int g_fail = 0;
static int g_pass = 0;
static void check(bool ok, const std::string &what) {
  std::cout << (ok ? "PASS: " : "FAIL: ") << what << std::endl;
  if (ok) ++g_pass; else ++g_fail;
}

// ---------------------------------------------------------------- certificates
static const char *kOb = "ob-x";

static std::string cert_text(const sp::Domain &d, const SemExpr &lhs,
                             const SemExpr &rhs, sp::Scheme s) {
  sp::ReplayCertificate c;
  c.obligation = kOb;
  c.kind = "equivalence";
  c.domain = d;
  c.lhs = expr_to_sexp(lhs);
  c.rhs = expr_to_sexp(rhs);
  c.source_hash = sp::semantics_hash(c.lhs);
  c.target_hash = sp::semantics_hash(c.rhs);
  c.verdict = Verdict::Proved;
  c.scheme = s;
  return c.to_json();
}

// Replay (lhs, rhs) over `d` with the request bound to those exact terms, the
// way `execute_strict` binds them.
static sp::ReplayResult replay_as(const sp::Domain &d, const SemExpr &lhs,
                                  const SemExpr &rhs, sp::Scheme s,
                                  std::string *wire = nullptr) {
  const std::string cj = cert_text(d, lhs, rhs, s);
  if (wire) *wire = cj;
  sp::ReplayRequest q;
  q.certificate_json = cj;
  q.obligation_id = kOb;
  q.kind = "equivalence";
  q.domain = d;
  q.source_semantics = expr_to_sexp(lhs);
  q.target_semantics = expr_to_sexp(rhs);
  q.source_hash = sp::semantics_hash(q.source_semantics);
  q.target_hash = sp::semantics_hash(q.target_semantics);
  return auth::replay(q);
}

static std::string read_scheme(const std::string &wire) {
  const json::J doc = json::parse(wire);
  if (const json::J *rep = doc.get("replay"))
    if (const json::J *s = rep->get("scheme")) return s->s;
  return "<none>";
}

// ---------------------------------------------------------------- verdict class
enum class Cls { Proved, Counterexample, Refused };

static Cls cls(const sp::ReplayResult &r) {
  if (r.verified()) return Cls::Proved;
  if (r.code == "counterexample") return Cls::Counterexample;
  return Cls::Refused;
}
static const char *cls_name(Cls c) {
  switch (c) {
  case Cls::Proved: return "proved";
  case Cls::Counterexample: return "counterexample";
  case Cls::Refused: return "refused";
  }
  return "?";
}
static std::string status_name(sp::ReplayStatus s) {
  switch (s) {
  case sp::ReplayStatus::Verified: return "Verified";
  case sp::ReplayStatus::Rejected: return "Rejected";
  case sp::ReplayStatus::Unsupported: return "Unsupported";
  case sp::ReplayStatus::Unknown: return "Unknown";
  }
  return "?";
}

struct Four {
  sp::ReplayResult aut, ex, af, po;
  std::string wire_scheme;  // what Auto actually emitted
};

static Four replay_four(const sp::Domain &d, const SemExpr &lhs, const SemExpr &rhs) {
  Four f;
  f.aut = replay_as(d, lhs, rhs, sp::Scheme::Auto, &f.wire_scheme);
  f.wire_scheme = read_scheme(f.wire_scheme);
  f.ex = replay_as(d, lhs, rhs, sp::Scheme::Exhaustive);
  f.af = replay_as(d, lhs, rhs, sp::Scheme::Affine);
  f.po = replay_as(d, lhs, rhs, sp::Scheme::Polynomial);
  return f;
}

// The core cross-check.
//   * Auto must emit exactly the scheme the documented dispatcher selects.
//   * No scheme may report `proved` while another reports a counterexample.
//   * For a true identity: Auto proves it and NO scheme reports a counterexample.
//   * For a false pair: Auto does not prove it and NO scheme proves it.
static Four cross_check(const std::string &name, const sp::Domain &d,
                        const SemExpr &lhs, const SemExpr &rhs, bool identity) {
  const Four f = replay_four(d, lhs, rhs);
  const sp::Scheme want = auth::select_scheme(d, lhs, rhs);
  bool ok = true;
  std::string why;

  if (f.wire_scheme != sp::scheme_name(want)) {
    ok = false;
    why += " dispatcher emitted '" + f.wire_scheme + "' want '" +
           sp::scheme_name(want) + "'";
  }
  const Cls c[4] = {cls(f.aut), cls(f.ex), cls(f.af), cls(f.po)};
  const sp::ReplayResult *r[4] = {&f.aut, &f.ex, &f.af, &f.po};
  const char *nm[4] = {"auto", "exhaustive", "affine", "polynomial"};
  bool any_proved = false, any_cex = false;
  for (int i = 0; i < 4; ++i) {
    any_proved = any_proved || c[i] == Cls::Proved;
    any_cex = any_cex || c[i] == Cls::Counterexample;
  }
  if (any_proved && any_cex) {
    ok = false;
    why += " schemes disagree (proved and counterexample)";
  }
  if (identity) {
    if (c[0] != Cls::Proved) { ok = false; why += " auto did not prove an identity"; }
    if (any_cex) { ok = false; why += " an identity produced a counterexample"; }
  } else {
    if (any_proved) { ok = false; why += " a false pair was proved"; }
    if (c[0] == Cls::Proved) { ok = false; why += " auto proved a false pair"; }
  }
  if (!ok) {
    why += " [";
    for (int i = 0; i < 4; ++i)
      why += std::string(nm[i]) + "=" + cls_name(c[i]) + "/" +
             status_name(r[i]->status) + "(" + r[i]->code + ") ";
    why += "]";
  }
  check(ok, name + (ok ? "" : why));
  return f;
}

// ---------------------------------------------------------------- term helpers
static SemExpr V(const std::string &n, unsigned w) { return e_var(n, w); }
static SemExpr C(long long v, unsigned w) { return e_const(v, w); }
static SemExpr B(Op o, const SemExpr &a, const SemExpr &b) { return e_bin(o, a, b); }

static SemExpr subst(const SemExpr &e, const std::map<std::string, std::string> &m) {
  if (e.op == Op::Var) {
    auto it = m.find(e.name);
    if (it == m.end()) return e;
    SemExpr r = e;
    r.name = it->second;
    return r;
  }
  SemExpr r = e;
  r.args.clear();
  for (const auto &a : e.args) r.args.push_back(subst(a, m));
  return r;
}

// Balanced Add tree over the atoms, built with moves so construction is linear.
static SemExpr balanced_add(std::vector<SemExpr> atoms, unsigned w) {
  while (atoms.size() > 1) {
    std::vector<SemExpr> next;
    next.reserve(atoms.size() / 2 + 1);
    for (std::size_t i = 0; i + 1 < atoms.size(); i += 2)
      next.push_back(B(Op::Add, std::move(atoms[i]), std::move(atoms[i + 1])));
    if (atoms.size() % 2) next.push_back(std::move(atoms.back()));
    atoms = std::move(next);
  }
  return atoms.empty() ? C(0, w) : std::move(atoms[0]);
}

// Left-leaning Add chain with `leaves` leaves; the deepest node sits at depth
// leaves-1 (each Add adds one level).
static SemExpr left_chain(const std::string &n, unsigned w, unsigned leaves) {
  SemExpr t = V(n, w);
  for (unsigned i = 1; i < leaves; ++i) t = B(Op::Add, std::move(t), V(n, w));
  return t;
}

// ==========================================================================
// 1. The scheme map: the constants and the dispatcher decision rule.
// ==========================================================================
static void section_scheme_map() {
  std::cout << "\n-- 1. scheme map --\n";
  check(sp::kMaxDomainBits == 20, "kMaxDomainBits == 20 (exhaustive-replay bound)");
  check(sp::kMaxDomainVars == 4, "kMaxDomainVars == 4");
  check(sp::kMaxPolynomialWork == 65536, "kMaxPolynomialWork == 65536");
  check(sp::kMaxPolynomialTerms == 512, "kMaxPolynomialTerms == 512");
  check(sp::kMaxPolynomialDegree == 16, "kMaxPolynomialDegree == 16");
  check(sp::kMaxPolynomialDepth == 128, "kMaxPolynomialDepth == 128");
  check(std::string(sp::kReplayScheme) == "exhaustive-bitvector" &&
            std::string(sp::kAffineScheme) == "modular-affine-v1" &&
            std::string(sp::kPolynomialScheme) == "modular-polynomial-v1",
        "wire scheme names are stable");

  const SemExpr x8 = V("x", 8), y8 = V("y", 8);
  // Rule 1: an enumerable domain always wins, whatever the term shape.
  check(auth::select_scheme({8, {"x", "y"}}, B(Op::Mul, x8, y8), B(Op::Mul, y8, x8)) ==
            sp::Scheme::Exhaustive,
        "8x2=16 bits => Exhaustive even for a non-affine term");
  check(auth::select_scheme({5, {"a", "b", "c", "d"}}, C(0, 5), C(0, 5)) ==
            sp::Scheme::Exhaustive,
        "5x4=20 bits (exactly kMaxDomainBits) => Exhaustive");
  // Rule 2: too wide + both sides affine => Affine.
  const SemExpr x21 = V("x", 21);
  check(auth::select_scheme({21, {"x"}}, B(Op::Add, x21, C(1, 21)),
                            B(Op::Add, C(1, 21), x21)) == sp::Scheme::Affine,
        "21x1=21 bits with affine terms => Affine");
  check(auth::select_scheme({64, {"x", "y"}}, B(Op::Add, V("x", 64), V("y", 64)),
                            B(Op::Add, V("y", 64), V("x", 64))) == sp::Scheme::Affine,
        "64x2=128 bits with affine terms => Affine");
  // Rule 3: too wide + not affine => Polynomial.
  check(auth::select_scheme({64, {"x", "y"}}, B(Op::Mul, V("x", 64), V("y", 64)),
                            B(Op::Mul, V("y", 64), V("x", 64))) == sp::Scheme::Polynomial,
        "64x2=128 bits with a product => Polynomial");
  // A term neither scheme can analyse is still labelled Polynomial and refused.
  check(auth::select_scheme({64, {"x", "y"}}, B(Op::And, V("x", 64), V("y", 64)),
                            B(Op::And, V("y", 64), V("x", 64))) == sp::Scheme::Polynomial,
        "an unsupported term at a wide domain is labelled Polynomial (then refused)");
  check(sp::scheme_name(sp::Scheme::Auto) == std::string("auto"),
        "Scheme::Auto is not a wire scheme name");
}

// ==========================================================================
// 2. Exhaustive small domains: every width 1..8, all three schemes.
// ==========================================================================
static void section_small_domains() {
  std::cout << "\n-- 2. exhaustive small domains, widths 1..8 --\n";
  for (unsigned w = 1; w <= 8; ++w) {
    const sp::Domain d{w, {"x", "y"}};
    const SemExpr x = V("x", w), y = V("y", w);

    // Commutativity, a true identity for every width.
    const SemExpr sum_xy = B(Op::Add, x, y), sum_yx = B(Op::Add, y, x);
    const Four f = cross_check("w" + std::to_string(w) + " (x+y)==(y+x)", d, sum_xy,
                               sum_yx, true);
    // Cancellation is affine and polynomial; both must agree with enumeration.
    cross_check("w" + std::to_string(w) + " (x-y)+y==x", d,
                B(Op::Add, B(Op::Sub, x, y), y), x, true);
    // A false pair must never be proved by any scheme. At width 1 subtraction
    // and addition coincide (x-y == x+y == y-x), so this pair is only false
    // for w >= 2.
    if (w >= 2)
      cross_check("w" + std::to_string(w) + " (x-y)==(y-x) false", d,
                  B(Op::Sub, x, y), B(Op::Sub, y, x), false);

    const std::uint64_t want = std::uint64_t{1} << (2 * w);
    check(f.aut.verified() && f.ex.assignments == (std::size_t)want,
          "w" + std::to_string(w) + " exhaustive enumerated all " +
              std::to_string(want) + " assignments (got " +
              std::to_string(f.ex.assignments) + ")");
  }
  // Widths 1..8 are all inside the bound, so Auto is always exhaustive here.
  for (unsigned w = 1; w <= 8; ++w)
    check(sp::auth::select_scheme({w, {"x", "y"}}, V("x", w), V("y", w)) ==
              sp::Scheme::Exhaustive,
          "w" + std::to_string(w) + " x2 stays inside kMaxDomainBits");
}

// ==========================================================================
// 3. Overflow: intermediate values wrap modulo 2^width at every scheme.
// ==========================================================================
static void section_overflow() {
  std::cout << "\n-- 3. modular overflow --\n";
  {  // 4-bit wrap: 15 + 1 == 0.
    const sp::Domain d{4, {"x"}};
    cross_check("w4 (x+15)+1 == x", d,
                B(Op::Add, B(Op::Add, V("x", 4), C(15, 4)), C(1, 4)), V("x", 4), true);
    cross_check("w4 x-1 == x+15", d, B(Op::Sub, V("x", 4), C(1, 4)),
                B(Op::Add, V("x", 4), C(15, 4)), true);
  }
  {  // 8-bit coefficient that is 0 mod 2^8 but not 0 as an integer.
    const sp::Domain d{8, {"x"}};
    cross_check("w8 256*x == 0", d, B(Op::Mul, C(256, 8), V("x", 8)), C(0, 8), true);
    cross_check("w8 256*x == x is false", d, B(Op::Mul, C(256, 8), V("x", 8)),
                V("x", 8), false);
    cross_check("w8 (x-1)+1 == x", d,
                B(Op::Add, B(Op::Sub, V("x", 8), C(1, 8)), C(1, 8)), V("x", 8), true);
    cross_check("w8 x+255+1 == x", d,
                B(Op::Add, B(Op::Add, V("x", 8), C(255, 8)), C(1, 8)), V("x", 8), true);
    cross_check("w8 x+1 == x is false", d, B(Op::Add, V("x", 8), C(1, 8)),
                V("x", 8), false);
  }
  {  // 64-bit wrap decided symbolically: exhaustive refuses, both others decide.
    const sp::Domain d{64, {"x"}};
    cross_check("w64 (x-1)+1 == x", d,
                B(Op::Add, B(Op::Sub, V("x", 64), C(1, 64)), C(1, 64)), V("x", 64), true);
    const Four f = replay_four(d, B(Op::Add, V("x", 64), C(1, 64)), V("x", 64));
    check(cls(f.aut) == Cls::Counterexample && cls(f.af) == Cls::Counterexample &&
              cls(f.po) == Cls::Counterexample,
          "w64 x+1 == x is a counterexample for auto/affine/polynomial");
    check(f.ex.status == sp::ReplayStatus::Unknown && f.ex.code == "domain_too_large",
          "w64 forced-exhaustive refuses as Unknown/domain_too_large (not proved)");
  }
}

// ==========================================================================
// 4. Cancellation.
// ==========================================================================
static void section_cancellation() {
  std::cout << "\n-- 4. cancellation --\n";
  for (unsigned w : {4u, 8u, 16u, 32u, 64u}) {
    const sp::Domain d{w, {"x", "y"}};
    const SemExpr x = V("x", w), y = V("y", w);
    cross_check("w" + std::to_string(w) + " (x-y)+y == x", d,
                B(Op::Add, B(Op::Sub, x, y), y), x, true);
    cross_check("w" + std::to_string(w) + " (x+y)-y == x", d,
                B(Op::Sub, B(Op::Add, x, y), y), x, true);
    cross_check("w" + std::to_string(w) + " x-(x-y) == y", d,
                B(Op::Sub, x, B(Op::Sub, x, y)), y, true);
    if (w >= 2)
      cross_check("w" + std::to_string(w) + " x-(x-y) == x is false", d,
                  B(Op::Sub, x, B(Op::Sub, x, y)), x, false);
  }
  {  // (x + c) - c == x for several constants, width 8.
    const sp::Domain d{8, {"x"}};
    for (long long c : {0LL, 1LL, 7LL, 255LL, 256LL, -1LL}) {
      const SemExpr x = V("x", 8);
      cross_check("w8 (x+" + std::to_string(c) + ")-" + std::to_string(c) + " == x", d,
                  B(Op::Sub, B(Op::Add, x, C(c, 8)), C(c, 8)), x, true);
    }
  }
  {  // (x - y) - z == x - (y + z): associativity of the additive group.
    const sp::Domain d{8, {"x", "y", "z"}};
    const SemExpr x = V("x", 8), y = V("y", 8), z = V("z", 8);
    cross_check("w8 (x-y)-z == x-(y+z)", d,
                B(Op::Sub, B(Op::Sub, x, y), z), B(Op::Sub, x, B(Op::Add, y, z)), true);
  }
}

// ==========================================================================
// 5. Variable permutations: a symmetric identity over all permutations, and a
//    non-symmetric pair that must fail for at least one permutation.
// ==========================================================================
static void section_permutations() {
  std::cout << "\n-- 5. variable permutations --\n";
  // All permutations of a name list, as substitution maps.
  auto permutations = [](std::vector<std::string> names) {
    std::vector<std::vector<std::string>> out;
    const std::vector<std::string> base = names;
    std::sort(names.begin(), names.end());
    do {
      (void)base;
      out.push_back(names);
    } while (std::next_permutation(names.begin(), names.end()));
    return out;
  };

  {  // 2 variables: (x+y) == (y+x), both orders.
    const sp::Domain d{8, {"x", "y"}};
    const SemExpr lhs = B(Op::Add, V("x", 8), V("y", 8));
    const SemExpr rhs = B(Op::Add, V("y", 8), V("x", 8));
    int proved = 0;
    for (const auto &p : permutations({"x", "y"})) {
      std::map<std::string, std::string> m{{"x", p[0]}, {"y", p[1]}};
      const Four f = replay_four(d, subst(lhs, m), subst(rhs, m));
      proved += cls(f.aut) == Cls::Proved ? 1 : 0;
      check(cls(f.aut) == Cls::Proved && cls(f.af) == Cls::Proved &&
                cls(f.po) == Cls::Proved,
            "2-var symmetric identity proved for p=(" + p[0] + "," + p[1] + ")");
    }
    check(proved == 2, "both 2-variable permutations proved");
  }

  {  // 3 variables: (x+y)+z == z+(y+x), all six permutations.
    const sp::Domain d{8, {"x", "y", "z"}};
    const SemExpr lhs = B(Op::Add, B(Op::Add, V("x", 8), V("y", 8)), V("z", 8));
    const SemExpr rhs = B(Op::Add, V("z", 8), B(Op::Add, V("y", 8), V("x", 8)));
    int proved = 0;
    for (const auto &p : permutations({"x", "y", "z"})) {
      std::map<std::string, std::string> m{{"x", p[0]}, {"y", p[1]}, {"z", p[2]}};
      const Four f = replay_four(d, subst(lhs, m), subst(rhs, m));
      proved += cls(f.aut) == Cls::Proved ? 1 : 0;
      if (cls(f.aut) != Cls::Proved || cls(f.af) != Cls::Proved)
        check(false, "3-var permutation " + p[0] + p[1] + p[2] + " proved");
    }
    check(proved == 6, "all 6 three-variable permutations proved (" +
                           std::to_string(proved) + "/6)");
  }

  {  // 4 variables: a+b+c+d == d+c+b+a, all 24 permutations. 8*4 = 32 > 20, so
     // Auto is affine; exhaustive is forced separately (it must refuse here).
    const sp::Domain d{8, {"a", "b", "c", "d"}};
    const SemExpr lhs = B(Op::Add, B(Op::Add, B(Op::Add, V("a", 8), V("b", 8)),
                                          V("c", 8)), V("d", 8));
    const SemExpr rhs = B(Op::Add, V("d", 8), B(Op::Add, V("c", 8),
                                             B(Op::Add, V("b", 8), V("a", 8))));
    int proved = 0;
    for (const auto &p : permutations({"a", "b", "c", "d"})) {
      std::map<std::string, std::string> m{
          {"a", p[0]}, {"b", p[1]}, {"c", p[2]}, {"d", p[3]}};
      const Four f = replay_four(d, subst(lhs, m), subst(rhs, m));
      proved += cls(f.aut) == Cls::Proved ? 1 : 0;
      if (cls(f.aut) != Cls::Proved || cls(f.af) != Cls::Proved ||
          cls(f.po) != Cls::Proved)
        check(false, "4-var permutation " + p[0] + p[1] + p[2] + p[3] + " proved");
    }
    check(proved == 24, "all 24 four-variable permutations proved (" +
                            std::to_string(proved) + "/24)");
    const Four f = replay_four(d, lhs, rhs);
    check(f.ex.status == sp::ReplayStatus::Unknown && f.ex.code == "domain_too_large",
          "4-var 8-bit domain refuses forced exhaustive (32 > kMaxDomainBits)");
  }

  {  // 4 variables enumerated for real: width 4 x 4 vars = 16 bits, so the
     // 65,536-point domain cross-checks all four schemes against enumeration
     // for six permutations. (The 20-bit boundary is exercised in section 8.)
    const sp::Domain d{4, {"a", "b", "c", "d"}};
    const SemExpr lhs = B(Op::Add, B(Op::Add, B(Op::Add, V("a", 4), V("b", 4)),
                                          V("c", 4)), V("d", 4));
    const SemExpr rhs = B(Op::Add, V("d", 4), B(Op::Add, V("c", 4),
                                             B(Op::Add, V("b", 4), V("a", 4))));
    int proved = 0, sampled = 0;
    for (const auto &p : permutations({"a", "b", "c", "d"})) {
      if (sampled++ == 6) break;
      std::map<std::string, std::string> m{
          {"a", p[0]}, {"b", p[1]}, {"c", p[2]}, {"d", p[3]}};
      const Four f = replay_four(d, subst(lhs, m), subst(rhs, m));
      proved += (cls(f.aut) == Cls::Proved && cls(f.ex) == Cls::Proved &&
                 cls(f.af) == Cls::Proved && cls(f.po) == Cls::Proved)
                    ? 1 : 0;
    }
    check(proved == 6, "w4x4 (16-bit domain) 6 permutations: exhaustive + affine + "
                       "polynomial all agree (" + std::to_string(proved) + "/6)");
  }

  {  // Non-symmetric: x-y vs y-x. Every permutation must FAIL; at least one is
     // required to, and none may be proved.
    const sp::Domain d{8, {"x", "y"}};
    const SemExpr lhs = B(Op::Sub, V("x", 8), V("y", 8));
    const SemExpr rhs = B(Op::Sub, V("y", 8), V("x", 8));
    int failed = 0;
    for (const auto &p : permutations({"x", "y"})) {
      std::map<std::string, std::string> m{{"x", p[0]}, {"y", p[1]}};
      const Four f = replay_four(d, subst(lhs, m), subst(rhs, m));
      const bool not_proved = cls(f.aut) != Cls::Proved && cls(f.af) != Cls::Proved &&
                              cls(f.po) != Cls::Proved && cls(f.ex) != Cls::Proved;
      failed += not_proved ? 1 : 0;
      check(not_proved && cls(f.aut) == Cls::Counterexample,
            "non-symmetric x-y==y-x fails for p=(" + p[0] + "," + p[1] +
                ") with a counterexample");
    }
    check(failed >= 1, "the non-symmetric identity fails for at least one permutation");
  }
}

// ==========================================================================
// 6. Zero factors must not hide effects, unsupported subtrees or free
//    variables; a coefficient that vanishes mod 2^w must still be treated as
//    the integer it is, not as zero-by-accident.
// ==========================================================================
static sp::ReplayResult replay_text(const std::string &cj, const sp::Domain &req_dom,
                                    const std::string &src_sem,
                                    const std::string &tgt_sem) {
  sp::ReplayRequest q;
  q.certificate_json = cj;
  q.obligation_id = kOb;
  q.kind = "equivalence";
  q.domain = req_dom;
  q.source_semantics = src_sem;
  q.target_semantics = tgt_sem;
  q.source_hash = sp::semantics_hash(src_sem);
  q.target_hash = sp::semantics_hash(tgt_sem);
  return auth::replay(q);
}

static void section_zero_factors() {
  std::cout << "\n-- 6. zero factors and vanishing coefficients --\n";
  {  // 0 * effectful: the effect is NOT erased by the zero factor.
    const sp::Domain d{8, {"x"}};
    const SemExpr zero = C(0, 8);
    const std::vector<std::pair<std::string, SemExpr>> effectful{
        {"Load", e_load(8, V("x", 8))},
        {"Call", e_call("f", {V("x", 8)})},
        {"StateRead", e_state_read("s", 8)},
        {"Trap", e_trap()},
    };
    for (const auto &kv : effectful) {
      const SemExpr t = B(Op::Mul, zero, kv.second);
      for (sp::Scheme s : {sp::Scheme::Auto, sp::Scheme::Exhaustive,
                           sp::Scheme::Affine, sp::Scheme::Polynomial}) {
        const sp::ReplayResult r = replay_as(d, t, zero, s);
        check(!r.verified() && r.code == "effectful",
              "0*" + kv.first + " under " + sp::scheme_name(s) +
                  " is refused as effectful (not accidentally equal)");
      }
    }
  }
  {  // 0 * (x & y): exhaustive can evaluate it, the symbolic schemes refuse.
    const sp::Domain d{8, {"x", "y"}};
    const SemExpr t = B(Op::Mul, C(0, 8), B(Op::And, V("x", 8), V("y", 8)));
    const Four f = replay_four(d, t, C(0, 8));
    check(cls(f.aut) == Cls::Proved && cls(f.ex) == Cls::Proved,
          "0*(x&y)==0 is proved by enumeration and the dispatcher");
    check(f.af.status == sp::ReplayStatus::Unsupported &&
              f.af.code == "unsupported_scheme",
          "forced affine refuses 0*(x&y) as unsupported_scheme");
    check(f.po.status == sp::ReplayStatus::Unsupported &&
              f.po.reason.find("unsupported polynomial operation") != std::string::npos,
          "forced polynomial also refuses 0*(x&y): the expander visits both "
          "factors, so a zero coefficient never drops an unanalysed subterm");
    check(!(cls(f.af) == Cls::Counterexample) && !(cls(f.po) == Cls::Counterexample),
          "no scheme reports a counterexample for 0*(x&y)==0");
  }
  {  // A wider domain makes Auto pick polynomial, which REFUSES the unsupported
     // subtree even though the zero factor would erase it numerically. A zero
     // coefficient never licenses dropping an unanalysed subterm.
    const sp::Domain d{8, {"x", "y", "z"}};  // 8*3 = 24 > 20
    const SemExpr t = B(Op::Mul, C(0, 8), B(Op::And, V("x", 8), V("y", 8)));
    const Four f = replay_four(d, t, C(0, 8));
    check(f.wire_scheme == sp::kPolynomialScheme && !f.aut.verified() &&
              f.aut.code == "unsupported",
          "at 24 domain bits the dispatcher picks polynomial, which refuses "
          "0*(x&y) instead of erasing the unsupported factor");
    const sp::ReplayResult ex = replay_as(d, t, C(0, 8), sp::Scheme::Exhaustive);
    check(!ex.verified() && ex.status == sp::ReplayStatus::Unknown,
          "the same 24-bit domain is too large for forced exhaustive (Unknown)");
  }
  {  // 0 * undeclared-variable: the zero does not hide the free variable.
    const sp::Domain d{8, {"x"}};
    const SemExpr t = B(Op::Mul, C(0, 8), V("z", 8));
    for (sp::Scheme s : {sp::Scheme::Auto, sp::Scheme::Exhaustive,
                         sp::Scheme::Affine, sp::Scheme::Polynomial}) {
      const sp::ReplayResult r = replay_as(d, t, C(0, 8), s);
      check(!r.verified() &&
                r.reason.find("not declared in the domain") != std::string::npos,
            "0*z with z undeclared is refused under " + std::string(sp::scheme_name(s)));
    }
  }
  {  // 256*x == 0 mod 2^8: the coefficient is 0 mod 2^w but not as an integer.
    const sp::Domain d{8, {"x"}};
    const SemExpr lhs = B(Op::Mul, C(256, 8), V("x", 8));
    check(256 % 256 == 0 && 256 != 0,
          "the test coefficient 256 is 0 mod 2^8 and non-zero as an integer");
    const Four f = replay_four(d, lhs, C(0, 8));
    check(cls(f.aut) == Cls::Proved && cls(f.ex) == Cls::Proved &&
              cls(f.af) == Cls::Proved && cls(f.po) == Cls::Proved,
          "256*x == 0 is proved by all three schemes");
    // ... and it is NOT equal to x (a scheme that dropped the 256 would say so).
    const Four g = replay_four(d, lhs, V("x", 8));
    check(cls(g.ex) == Cls::Counterexample && cls(g.af) == Cls::Counterexample &&
              cls(g.po) == Cls::Counterexample,
          "256*x == x is a counterexample for all three schemes");
  }
  {  // x(x-1) is always even, though the formal polynomial is nonzero.
    for (const unsigned width : {8u, 32u}) {
      const auto x = V("x", width);
      const auto even = B(Op::Mul, x, B(Op::Sub, x, C(1, width)));
      const auto lhs = B(Op::Mul, C(std::uint64_t{1} << (width - 1), width), even);
      const Four f = replay_four({width, {"x"}}, lhs, C(0, width));
      check(width == 8 ? f.po.verified() && f.po.code == "proved" && f.po.assignments == 256
                       : f.po.status == sp::ReplayStatus::Unsupported &&
                         f.po.reason.find("equivalence is undecided") != std::string::npos,
            "coefficient mismatch for equivalent functions is never a disproof at w" +
                std::to_string(width));
    }
  }
  {  // Bitwise terms are outside the symbolic fragment: no scheme may guess.
    const sp::Domain d{8, {"x", "y"}};
    const Four f = replay_four(d, B(Op::And, V("x", 8), V("y", 8)),
                               B(Op::And, V("y", 8), V("x", 8)));
    check(cls(f.aut) == Cls::Proved && cls(f.ex) == Cls::Proved,
          "(x&y)==(y&x) is proved by enumeration");
    check(cls(f.af) == Cls::Refused && cls(f.po) == Cls::Refused,
          "the symbolic schemes refuse (x&y)==(y&x) instead of guessing");
  }
}

// ==========================================================================
// 7. Malformed certificates: every one is a refusal, none is `Verified`, and
//    the same document refuses identically twice.
// ==========================================================================
static json::J *jkey(json::J &o, const std::string &k) {
  for (auto &kv : o.obj)
    if (kv.first == k) return &kv.second;
  return nullptr;
}
static void jdel(json::J &o, const std::string &k) {
  for (std::size_t i = 0; i < o.obj.size(); ++i)
    if (o.obj[i].first == k) { o.obj.erase(o.obj.begin() + (long)i); return; }
}
static void jint(json::J &o, const std::string &k, long long v) {
  if (json::J *p = jkey(o, k)) { p->k = json::J::K::Int; p->i = v; return; }
  o.obj.emplace_back(k, json::J::I(v));
}
static void jstr(json::J &o, const std::string &k, const std::string &v) {
  if (json::J *p = jkey(o, k)) { p->k = json::J::K::Str; p->s = v; return; }
  o.obj.emplace_back(k, json::J::S(v));
}

static void expect_refusal(const std::string &name, const std::string &cj,
                           const sp::Domain &d, const std::string &src,
                           const std::string &tgt, sp::ReplayStatus want_status,
                           const std::string &want_code, const std::string &want_reason) {
  const sp::ReplayResult a = replay_text(cj, d, src, tgt);
  const sp::ReplayResult b = replay_text(cj, d, src, tgt);
  const bool ok = a.status == want_status && a.code == want_code &&
                  a.reason.find(want_reason) != std::string::npos &&
                  !a.verified() && b.status == a.status && b.code == a.code &&
                  b.reason == a.reason && b.replay_hash == a.replay_hash;
  check(ok, name + (ok ? "" : " [got " + status_name(a.status) + "/" + a.code +
                                   " '" + a.reason + "']"));
}

static void section_malformed() {
  std::cout << "\n-- 7. malformed certificates --\n";
  const sp::Domain d{8, {"x"}};
  const SemExpr x = V("x", 8);
  const SemExpr lhs = B(Op::Add, x, C(1, 8));
  const SemExpr rhs = B(Op::Add, C(1, 8), x);
  const std::string src = expr_to_sexp(lhs), tgt = expr_to_sexp(rhs);
  const std::string good = cert_text(d, lhs, rhs, sp::Scheme::Auto);

  // Sanity: the untouched document is accepted, so every mutation below is the
  // only reason for the refusal.
  check(replay_text(good, d, src, tgt).verified(),
        "the unmutated certificate is accepted (control)");

  expect_refusal("truncated JSON", good.substr(0, good.size() / 2), d, src, tgt,
                 sp::ReplayStatus::Rejected, "malformed", "malformed certificate JSON");

  {
    json::J j = json::parse(good);
    jdel(j, "replay");  // hashes + evidence are self-consistent, but no witness
    expect_refusal("self-hashed certificate with no witness", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Rejected, "malformed",
                   "carries no replayable witness");
  }
  {
    json::J j = json::parse(good);
    jint(*jkey(j, "domain"), "width", 4);  // wrong domain width
    expect_refusal("certificate domain narrower than the obligation", json::write(j), d,
                   src, tgt, sp::ReplayStatus::Rejected, "mismatch",
                   "does not exactly cover");
  }
  {
    // Certificate domain width 16 while the witness terms are 8-bit.
    const sp::Domain wide{16, {"x"}};
    const std::string cj = cert_text(wide, lhs, rhs, sp::Scheme::Auto);
    expect_refusal("witness width disagrees with the declared domain", cj, wide, src,
                   tgt, sp::ReplayStatus::Rejected, "malformed", "occurs at width");
  }
  {
    json::J j = json::parse(good);
    json::J vars = json::J::A();
    vars.arr.push_back(json::J::S("y"));
    *jkey(*jkey(j, "domain"), "variables") = std::move(vars);
    expect_refusal("certificate variable set differs from the obligation", json::write(j),
                   d, src, tgt, sp::ReplayStatus::Rejected, "mismatch",
                   "does not exactly cover");
  }
  {
    json::J j = json::parse(good);
    *jkey(*jkey(j, "replay"), "rhs") = json::J::S(expr_to_sexp(B(Op::Add, x, C(2, 8))));
    expect_refusal("tampered witness payload (no longer the target term)", json::write(j),
                   d, src, tgt, sp::ReplayStatus::Rejected, "malformed",
                   "not the target artifact's declared semantics");
  }
  {
    json::J j = json::parse(good);
    jstr(j, "evidence", "0");  // digest no longer matches the fields
    expect_refusal("tampered evidence digest", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Rejected, "malformed", "evidence digest does not match");
  }
  {
    // A self-consistent witness for a DIFFERENT term: the certificate's own
    // hashes are left alone, so the artifact binding is what refuses it.
    json::J j = json::parse(good);
    *jkey(*jkey(j, "replay"), "lhs") =
        json::J::S(expr_to_sexp(B(Op::Add, x, C(3, 8))));
    expect_refusal("certificate proves a different source term", json::write(j), d, src,
                   tgt, sp::ReplayStatus::Rejected, "malformed",
                   "not the source artifact's declared semantics");
  }
  {
    json::J j = json::parse(good);
    jstr(*jkey(j, "replay"), "scheme", "trust-me");
    expect_refusal("unknown replay scheme", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Unsupported, "unsupported",
                   "unsupported replay scheme");
  }
  {
    json::J j = json::parse(good);
    jstr(*jkey(j, "replay"), "scheme", "auto");
    expect_refusal("'auto' is not a wire scheme", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Unsupported, "unsupported",
                   "unsupported replay scheme");
  }
  {
    json::J j = json::parse(good);
    jstr(j, "obligation", "ob-y");
    expect_refusal("certificate authorizes a different obligation", json::write(j), d, src,
                   tgt, sp::ReplayStatus::Rejected, "mismatch", "obligation mismatch");
  }
  {
    json::J j = json::parse(good);
    jstr(j, "verdict", "unknown");
    expect_refusal("non-proof-grade verdict", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Rejected, "malformed", "not proof-grade");
  }
  {
    json::J j = json::parse(good);
    jint(j, "target_hash", 12345);  // claimed identity does not match the artifacts
    expect_refusal("stale claimed target hash", json::write(j), d, src, tgt,
                   sp::ReplayStatus::Rejected, "mismatch",
                   "do not match the artifacts");
  }
}

// ==========================================================================
// 8. Both sides of every budget boundary.
// ==========================================================================
static SemExpr monomial_sum(int want, unsigned w,
                            const std::vector<std::string> &vars) {
  std::vector<SemExpr> atoms;
  for (int i = 0; i <= 16 && (int)atoms.size() < want; ++i)
    for (int j = 0; i + j <= 16 && (int)atoms.size() < want; ++j)
      for (int k = 0; i + j + k <= 16 && (int)atoms.size() < want; ++k) {
        SemExpr m = C(1, w);
        for (int n = 0; n < i; ++n) m = B(Op::Mul, std::move(m), V(vars[0], w));
        for (int n = 0; n < j; ++n) m = B(Op::Mul, std::move(m), V(vars[1], w));
        for (int n = 0; n < k; ++n) m = B(Op::Mul, std::move(m), V(vars[2], w));
        atoms.push_back(std::move(m));
      }
  return balanced_add(std::move(atoms), w);
}

static void section_budgets() {
  std::cout << "\n-- 8. budget boundaries --\n";

  {  // kMaxDomainBits: product 20 must decide, 21 must refuse, under the SAME
     // forced scheme.
    const unsigned b = sp::kMaxDomainBits;
    const sp::Domain at{b, {"x"}}, over{b + 1, {"x"}};
    const SemExpr xa = V("x", b), xo = V("x", b + 1);
    const SemExpr al = B(Op::Add, xa, C(1, b)), ar = B(Op::Add, C(1, b), xa);
    const SemExpr ol = B(Op::Add, xo, C(1, b + 1)), orr = B(Op::Add, C(1, b + 1), xo);
    const sp::ReplayResult ok = replay_as(at, al, ar, sp::Scheme::Exhaustive);
    check(ok.verified() && ok.assignments == (std::size_t{1} << b),
          "kMaxDomainBits exactly (w20, 1 var): exhaustive decides over all " +
              std::to_string(std::uint64_t{1} << b) + " inputs");
    const sp::ReplayResult bad = replay_as(over, ol, orr, sp::Scheme::Exhaustive);
    check(!bad.verified() && bad.status == sp::ReplayStatus::Unknown &&
              bad.code == "domain_too_large",
          "kMaxDomainBits+1 (w21, 1 var): exhaustive refuses as Unknown/domain_too_large");
    // The same 21-bit pair is still decidable symbolically -- Auto never refuses.
    const Four f = replay_four(over, ol, orr);
    check(cls(f.aut) == Cls::Proved && f.wire_scheme == sp::kAffineScheme,
          "the 21-bit pair is proved by the dispatcher via affine replay");
  }

  {  // kMaxDomainVars: 4 must be accepted, 5 must be refused structurally.
    const unsigned v = sp::kMaxDomainVars;
    std::string why;
    check(sp::Domain{5, {"a", "b", "c", "d"}}.well_formed(why),
          "kMaxDomainVars variables are well formed (" + std::to_string(v) + ")");
    sp::Domain too_many{5, {"a", "b", "c", "d", "e"}};
    check(!too_many.well_formed(why), "kMaxDomainVars+1 variables are refused");
    SemExpr sum = C(1, 5);
    for (const char *n : {"a", "b", "c", "d"}) sum = B(Op::Add, sum, V(n, 5));
    const Four f = replay_four(sp::Domain{5, {"a", "b", "c", "d"}}, sum, sum);
    check(cls(f.aut) == Cls::Proved && f.aut.verified(),
          "a 4-variable domain is decided");
    // Five variables never reach a scheme: the certificate domain is refused.
    const std::string cj = cert_text(too_many, sum, sum, sp::Scheme::Affine);
    const sp::ReplayResult r = replay_text(cj, too_many, expr_to_sexp(sum), expr_to_sexp(sum));
    check(!r.verified() && r.status == sp::ReplayStatus::Unknown &&
              r.code == "domain_too_large" &&
              r.reason.find("at most 4 variables") != std::string::npos,
          "a 5-variable certificate domain is Unknown/domain_too_large");
  }

  {  // Polynomial degree: 16 decides, 17 refuses.
    const sp::Domain d{8, {"x"}};
    SemExpr p = V("x", 8);
    for (unsigned i = 1; i < sp::kMaxPolynomialDegree; ++i) p = B(Op::Mul, p, V("x", 8));
    const sp::ReplayResult at = replay_as(d, p, p, sp::Scheme::Polynomial);
    check(at.verified(), "polynomial degree 16 decides");
    const SemExpr p17 = B(Op::Mul, p, V("x", 8));
    const sp::ReplayResult over = replay_as(d, p17, p17, sp::Scheme::Polynomial);
    check(!over.verified() && over.status == sp::ReplayStatus::Unknown &&
              over.code == "budget_exhausted" &&
              over.reason.find("degree limit") != std::string::npos,
          "polynomial degree 17 refuses as Unknown/budget_exhausted");
  }

  {  // Expansion depth: deepest node at depth 128 decides, 129 refuses.
    const sp::Domain d{8, {"x"}};
    const unsigned at_depth = sp::kMaxPolynomialDepth + 1;  // leaves == depth+1
    const sp::ReplayResult at = replay_as(d, left_chain("x", 8, at_depth),
                                          left_chain("x", 8, at_depth),
                                          sp::Scheme::Polynomial);
    check(at.verified(), "expansion depth 128 (129 leaves) decides");
    const sp::ReplayResult over =
        replay_as(d, left_chain("x", 8, at_depth + 1), left_chain("x", 8, at_depth + 1),
                  sp::Scheme::Polynomial);
    check(!over.verified() && over.status == sp::ReplayStatus::Unknown &&
              over.code == "budget_exhausted" &&
              over.reason.find("expansion limit") != std::string::npos,
          "expansion depth 129 (130 leaves) refuses as Unknown/budget_exhausted");
  }

  {  // Monomials: 512 decides, 513 refuses.
    const sp::Domain d{8, {"a", "b", "c"}};
    const SemExpr at = monomial_sum((int)sp::kMaxPolynomialTerms, 8, {"a", "b", "c"});
    const sp::ReplayResult ok = replay_as(d, at, at, sp::Scheme::Polynomial);
    check(ok.verified(), "exactly kMaxPolynomialTerms monomials decide");
    const SemExpr over =
        monomial_sum((int)sp::kMaxPolynomialTerms + 1, 8, {"a", "b", "c"});
    const sp::ReplayResult bad = replay_as(d, over, over, sp::Scheme::Polynomial);
    check(!bad.verified() && bad.status == sp::ReplayStatus::Unknown &&
              bad.code == "budget_exhausted" &&
              bad.reason.find("term limit") != std::string::npos,
          "kMaxPolynomialTerms+1 monomials refuse as Unknown/budget_exhausted");
  }

  {  // Work: exactly kMaxPolynomialWork steps are accepted, one more refuses.
    const sp::Domain d{8, {"x"}};
    auth::PolynomialReplay r{d};
    auth::Polynomial out;
    auth::Powers key{};
    bool all = true;
    for (unsigned i = 0; i < sp::kMaxPolynomialWork; ++i) all = all && r.add(out, key, 1);
    check(all && r.remaining == 0,
          "exactly kMaxPolynomialWork (65536) work units are accepted");
    check(!r.add(out, key, 1) && r.error == "polynomial work limit exceeded" &&
              r.error_code == "budget_exhausted",
          "kMaxPolynomialWork+1 work units are refused");

    // End to end: the term limit and the work limit are different budgets. A
    // 512-monomial sum costs about 26.5k work units per expansion; replayed
    // against itself that fits, but wrapped in Sub(.,.) it does not.
    const sp::Domain dterms{8, {"a", "b", "c"}};
    const SemExpr a512 = monomial_sum((int)sp::kMaxPolynomialTerms, 8, {"a", "b", "c"});
    unsigned cost = 0;
    {
      auth::PolynomialReplay p{dterms};
      auth::Polynomial o;
      const bool expanded = p.expand(a512, o);
      cost = sp::kMaxPolynomialWork - p.remaining;
      check(expanded && o.size() == sp::kMaxPolynomialTerms,
            "the 512-monomial term expands to exactly 512 terms");
    }
    check(2 * cost <= sp::kMaxPolynomialWork &&
              4 * cost > sp::kMaxPolynomialWork,
          "work cost per expansion is " + std::to_string(cost) +
              ": 2x fits in the budget, 4x does not");
    const sp::ReplayResult okr = replay_as(dterms, a512, a512, sp::Scheme::Polynomial);
    check(okr.verified(), "replaying the term against itself stays inside the budget");
    const SemExpr over_term = B(Op::Sub, a512, a512);
    const sp::ReplayResult bad =
        replay_as(dterms, over_term, over_term, sp::Scheme::Polynomial);
    check(!bad.verified() && bad.status == sp::ReplayStatus::Unknown &&
              bad.code == "budget_exhausted" &&
              bad.reason.find("work limit") != std::string::npos,
          "a term over the work budget refuses as Unknown/budget_exhausted: " +
              bad.reason);
  }
}

// ==========================================================================
// 9. Deterministic refusal without partial publication, through the real
//    executor: a refused transformation publishes nothing and the second run
//    is byte-identical.
// ==========================================================================
static std::string program_payload(const SemExpr &e) {
  json::J o = json::J::O();
  o.obj.emplace_back("semantics", json::J::S(expr_to_sexp(e)));
  return json::write(o);
}

static json::J one_obligation_doc(unsigned width, const std::vector<std::string> &vars) {
  json::J d = json::J::O();
  d.obj.emplace_back("protocol", json::J::S(sp::kPipelineProtocol));
  d.obj.emplace_back("version", json::J::S("1.0.0"));
  d.obj.emplace_back("name", json::J::S("w04-crosscheck"));
  json::J stages = json::J::A();
  auto stage = [](const std::string &id, const std::string &facet,
                  std::vector<std::string> needs, std::vector<std::string> produces,
                  std::initializer_list<std::pair<std::string, std::string>> it,
                  std::initializer_list<std::pair<std::string, std::string>> ot,
                  const std::string &cert = "", const std::string &ob = "") {
    json::J s = json::J::O();
    s.obj.emplace_back("id", json::J::S(id));
    s.obj.emplace_back("facet", json::J::S(facet));
    json::J n = json::J::A();
    for (const auto &x : needs) n.arr.push_back(json::J::S(x));
    s.obj.emplace_back("needs", std::move(n));
    json::J p = json::J::A();
    for (const auto &x : produces) p.arr.push_back(json::J::S(x));
    s.obj.emplace_back("produces", std::move(p));
    json::J i = json::J::O();
    for (const auto &kv : it) i.obj.emplace_back(kv.first, json::J::S(kv.second));
    s.obj.emplace_back("input_types", std::move(i));
    json::J o = json::J::O();
    for (const auto &kv : ot) o.obj.emplace_back(kv.first, json::J::S(kv.second));
    s.obj.emplace_back("output_types", std::move(o));
    if (!cert.empty()) s.obj.emplace_back("certificate", json::J::S(cert));
    if (!ob.empty()) s.obj.emplace_back("obligation", json::J::S(ob));
    return s;
  };
  stages.arr.push_back(stage("ingest", "ingest", {}, {"model"}, {},
                             {{"model", "program"}}));
  stages.arr.push_back(stage("certify", "proof", {"model"}, {"cert"},
                             {{"model", "program"}}, {{"cert", "certificate"}}));
  stages.arr.push_back(stage("transform", "rewrite", {"model", "cert"}, {"program"},
                             {{"model", "program"}, {"cert", "certificate"}},
                             {{"program", "program"}}, "cert", "ob-x"));
  d.obj.emplace_back("stages", std::move(stages));
  json::J obs = json::J::A();
  json::J o = json::J::O();
  o.obj.emplace_back("id", json::J::S("ob-x"));
  o.obj.emplace_back("kind", json::J::S("equivalence"));
  o.obj.emplace_back("source", json::J::S("model"));
  o.obj.emplace_back("target", json::J::S("program"));
  o.obj.emplace_back("width", json::J::I((long long)width));
  json::J vs = json::J::A();
  for (const auto &v : vars) vs.arr.push_back(json::J::S(v));
  o.obj.emplace_back("variables", std::move(vs));
  obs.arr.push_back(std::move(o));
  d.obj.emplace_back("obligations", std::move(obs));
  return d;
}

static sp::StrictRun run_refusing(const json::J &doc, unsigned width,
                                  const std::vector<std::string> &vars,
                                  const SemExpr &lhs, const SemExpr &rhs,
                                  sp::Scheme s) {
  sp::StrictRunner runner = [&](const sp::StrictStage &stage,
                                const std::map<std::string, sp::StrictArtifact> &) {
    sp::StrictOutputs out;
    Artifact a;
    a.verified = true;
    if (stage.id == "ingest") {
      a.id = "model"; a.type = "program"; a.payload_json = program_payload(lhs);
    } else if (stage.id == "certify") {
      a.id = "cert"; a.type = "certificate";
      a.payload_json = cert_text(sp::Domain{width, vars}, lhs, rhs, s);
    } else {
      a.id = "program"; a.type = "program"; a.payload_json = program_payload(rhs);
    }
    out.by_name[a.id] = a;
    return out;
  };
  sp::StrictResolver resolver = [](const sp::StrictStage &stage,
                                   const std::map<std::string, sp::StrictArtifact> &av) {
    sp::StrictAcks acks;
    for (const auto &n : stage.needs) acks.emplace_back(n, av.at(n).provenance);
    return acks;
  };
  return sp::execute_strict_text(json::write(doc), runner, resolver);
}

static void section_deterministic_refusal() {
  std::cout << "\n-- 9. deterministic refusal, no partial publication --\n";
  const SemExpr x8 = V("x", 8);
  const SemExpr lhs = B(Op::Add, x8, C(1, 8));
  const SemExpr rhs = B(Op::Add, C(1, 8), x8);

  auto same_run = [](const sp::StrictRun &a, const sp::StrictRun &b) {
    if (a.ok != b.ok || a.diagnostics != b.diagnostics) return false;
    if (a.artifacts.size() != b.artifacts.size()) return false;
    for (const auto &kv : a.artifacts) {
      auto it = b.artifacts.find(kv.first);
      if (it == b.artifacts.end()) return false;
      if (it->second.provenance != kv.second.provenance) return false;
      if (it->second.payload_json != kv.second.payload_json) return false;
    }
    return true;
  };

  {  // Control: the same document accepts when the scheme applies.
    const sp::StrictRun ok = run_refusing(one_obligation_doc(8, {"x"}), 8, {"x"}, lhs,
                                          rhs, sp::Scheme::Auto);
    check(ok.ok && ok.artifacts.count("program") == 1 &&
              ok.artifacts.at("program").proof_authorized,
          "control: an 8-bit affine certificate is accepted and published");
  }

  {  // 21-bit domain with a forced-exhaustive certificate: refused.
    const auto doc = one_obligation_doc(21, {"x"});
    const SemExpr x21 = V("x", 21);
    const SemExpr l21 = B(Op::Add, x21, C(1, 21));
    const SemExpr r21 = B(Op::Add, C(1, 21), x21);
    const sp::StrictRun a = run_refusing(doc, 21, {"x"}, l21, r21, sp::Scheme::Exhaustive);
    const sp::StrictRun b = run_refusing(doc, 21, {"x"}, l21, r21, sp::Scheme::Exhaustive);
    check(!a.ok && a.artifacts.count("program") == 0,
          "domain_too_large refusal publishes no target artifact");
    check(a.artifacts.count("model") == 1 && a.artifacts.count("cert") == 1,
          "the refused run keeps only the earlier stages' artifacts (documented)");
    bool named = false;
    for (const auto &d : a.diagnostics)
      if (d.find("domain_too_large") != std::string::npos) named = true;
    check(named, "the refusal diagnostic names domain_too_large");
    check(same_run(a, b), "repeating the same refusal is byte-identical");
    check(!a.replayed.count("transform"),
          "the refused stage records no completed replay");
  }

  {  // Work-budget exhaustion through the executor.
    const sp::Domain d{8, {"a", "b", "c"}};
    const SemExpr a512 = monomial_sum((int)sp::kMaxPolynomialTerms, 8, {"a", "b", "c"});
    const SemExpr t = B(Op::Sub, a512, a512);
    const auto doc = one_obligation_doc(8, {"a", "b", "c"});
    const sp::StrictRun a = run_refusing(doc, 8, {"a", "b", "c"}, t, t,
                                        sp::Scheme::Polynomial);
    const sp::StrictRun b = run_refusing(doc, 8, {"a", "b", "c"}, t, t,
                                        sp::Scheme::Polynomial);
    (void)d;
    check(!a.ok && a.artifacts.count("program") == 0,
          "budget_exhausted refusal publishes no target artifact");
    bool named = false;
    for (const auto &dg : a.diagnostics)
      if (dg.find("budget_exhausted") != std::string::npos) named = true;
    check(named, "the refusal diagnostic names budget_exhausted");
    check(same_run(a, b), "repeating the budget refusal is byte-identical");
  }

  {  // Structural refusal (5 variables) publishes nothing at all and never runs.
    const auto doc = one_obligation_doc(5, {"a", "b", "c", "d", "e"});
    const sp::StrictRun a = run_refusing(doc, 5, {"a", "b", "c", "d", "e"}, V("a", 5),
                                        V("a", 5), sp::Scheme::Affine);
    const sp::StrictRun b = run_refusing(doc, 5, {"a", "b", "c", "d", "e"}, V("a", 5),
                                        V("a", 5), sp::Scheme::Affine);
    check(!a.ok && a.artifacts.empty() && a.order.empty(),
          "a 5-variable obligation is refused before any stage runs");
    check(same_run(a, b), "repeating the structural refusal is byte-identical");
  }
}

int main() {
  section_scheme_map();
  section_small_domains();
  section_overflow();
  section_cancellation();
  section_permutations();
  section_zero_factors();
  section_malformed();
  section_budgets();
  section_deterministic_refusal();
  std::cout << "\n==== REPLAY CROSSCHECK: PASS=" << g_pass << " FAIL=" << g_fail
            << " ====" << std::endl;
  return g_fail == 0 ? 0 : 1;
}
