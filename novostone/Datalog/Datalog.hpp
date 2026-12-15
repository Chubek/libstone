#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <stdexcept>
#include <variant>
#include <vector>

namespace novostone::datalog {
using Value = std::variant<std::int64_t, std::string>;
using Tuple = std::vector<Value>;
using Relation = std::set<Tuple>;
using Facts = std::map<std::string, Relation>;
enum class Type { Integer, Symbol };
struct Term {
  enum class Kind { Variable, Constant, Wildcard };
  Kind kind;
  Value value;
  static Term var(std::string name);
  static Term constant(Value value);
  static Term any();
};
struct Atom {
  std::string relation;
  std::vector<Term> terms;
  bool negated = false;
};
// Arguments are integer terms. For exists, the first two are inclusive
// bounds for w. Remaining arguments map to x0, x1, ... in the formula.
struct SmtGuard {
  std::string formula;
  std::vector<Term> arguments;
  bool exists = false;
};
struct Rule {
  Atom head;
  std::vector<Atom> body;
  std::vector<SmtGuard> guards = {};
};
struct Schema {
  std::vector<Type> columns;
  bool derived = false;
  std::vector<std::string> names = {}; // Optional input labels, in column order.
};
struct Limits { std::size_t facts = 1000000; std::size_t work = 10000000; };
class BudgetExceeded : public std::runtime_error { public: using std::runtime_error::runtime_error; };
enum class Evaluation { SemiNaive, Naive };
struct Statistics {
  std::size_t rounds = 0;
  std::size_t rule_evaluations = 0;
  std::size_t tuple_visits = 0;
  std::size_t index_builds = 0;
  std::size_t smt_checks = 0;
};
struct Result {
  Relation rows;
  std::set<std::string> dependencies;
  std::size_t work = 0;
  Statistics statistics;
};

// Finite, function-free, typed Datalog with safe stratified negation.
class Program {
public:
  void declare(std::string name, std::vector<Type> columns, bool derived = false,
               std::vector<std::string> names = {});
  void add(Rule rule);
  void validate() const;
  void validate_rule(const Rule& rule) const;
  void validate_fact(const std::string& relation, const Tuple& tuple) const;
  const std::map<std::string, Schema>& schemas() const { return schemas_; }
  const std::vector<Rule>& rules() const { return rules_; }
  // Canonical complete schema/rule identity, not a hash or an executable parser.
  std::string signature() const;
  std::set<std::string> dependencies(const std::string& goal) const;
  Result evaluate(const Facts& facts, const std::string& goal, Limits limits = {},
                  Evaluation evaluation = Evaluation::SemiNaive) const;
private:
  std::map<std::string, std::size_t> strata() const;
  std::map<std::string, Schema> schemas_;
  std::vector<Rule> rules_;
};
std::string dump(const Relation& relation);

struct Module { Program program; Facts facts; };
struct ParseLimits { std::size_t bytes = 1024 * 1024; std::size_t statements = 10000; };
class ParseError : public std::invalid_argument {
public:
  ParseError(std::string source, std::string_view text, std::size_t offset, const std::string& message);
  std::string source;
  std::size_t offset, line, column; // One-based line/column; zero-based byte offset.
};
// Decode csv, csv_header, json or yaml into a declared base relation.
// Returns input row count before deduplication. No changes on invalid data.
std::size_t load_data(Module& module, const std::string& relation, std::string_view format,
                      std::string_view data, ParseLimits limits = {});
// Aurocks syntax -> ASDL tree -> validated typed rules/facts. No file I/O or
// executable directives. Concurrent calls are safe; parsing itself is serialized.
Module parse(std::string_view text, std::string source = "<datalog>", ParseLimits limits = {});
// Deterministic source, preserving rule order and all C++ names/symbol bytes.
std::string dump(const Module& module);
} // namespace novostone::datalog
