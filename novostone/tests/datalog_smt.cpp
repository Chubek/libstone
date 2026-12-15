#include "novostone/Datalog/Datalog.hpp"

using namespace novostone::datalog;

namespace {
void check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

template<class Error, class F> void rejects(F action) {
  try { action(); } catch (const Error&) { return; }
  throw std::runtime_error("expected rejection");
}
}

int main() {
  const auto module = parse(R"dl(
    .decl Edge(integer, integer).
    .decl Skip(integer).
    .decl Reach(integer) derived.
    .decl Even(integer) derived.
    Edge(0, 1). Edge(1, 2). Edge(2, 3). Edge(3, 4). Edge(4, 5). Edge(5, 6).
    Skip(4).
    Reach(0) :- .
    Reach(Y) :- @smt("(and (< x0 x1) (<= x1 5))", X, Y), Reach(X), Edge(X, Y).
    Even(X) :- Reach(X), !Skip(X), @exists("(= (* 2 w) x0)", 0, X, X).
  )dl");
  const auto copy = parse(dump(module));
  check(copy.program.signature() == module.program.signature(), "round trip");
  for (auto mode : {Evaluation::Naive, Evaluation::SemiNaive}) {
    auto result = copy.program.evaluate(copy.facts, "Even", {}, mode);
    check(result.rows == Relation{{0L}, {2L}}, "recursive guarded join");
    check(result.statistics.smt_checks > 0, "missing SMT checks");
    check(result.dependencies == std::set<std::string>{"Edge", "Skip"}, "dependencies");
  }
  const std::string prefix = ".decl N(integer). .decl S(symbol). .decl P(integer) derived. P(1) :- ";
  for (auto body : {
      R"dl(@smt("true", X))dl", R"dl(@smt("true", _))dl", R"dl(S(X), @smt("true", X))dl",
      R"dl(@smt("(= x0 1)"))dl", R"dl(@exists("true", 1))dl", R"dl(@smt(1))dl",
      R"dl(@smt("true (exit)"))dl", R"dl(@smt("(or true false)"))dl",
      R"dl(N(X), @smt("(= (* x0 x0) 4)", X))dl"})
    rejects<ParseError>([&] { parse(prefix + body + "."); });

  auto guard = [&](const std::string& body) { return parse(prefix + body + ".").program; };
  check(guard("@smt(\"true\")").signature() != guard("@smt(\"false\")").signature(), "identity");
  check(guard("@exists(\"true\", 3, 2)").evaluate({}, "P").rows.empty(), "empty domain");
  check(guard(R"dl(@smt("(> (+ x0 1) x0)", 9223372036854775807),
      @exists("(= (* 2 w) x0)", -5, -1, -6))dl").evaluate({}, "P").rows.size() == 1, "exact arithmetic");
  rejects<BudgetExceeded>([&] {
    guard("@exists(\"false\", -9223372036854775808, 9223372036854775807)").evaluate({}, "P");
  });
  rejects<BudgetExceeded>([&] {
    guard("@exists(\"true\", 0, 100)").evaluate({}, "P", {100, 50});
  });
}
