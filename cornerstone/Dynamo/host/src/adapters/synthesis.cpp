// Synthesis facet adapter: binds to headstone/SMTLIB2 with a bounded,
// CEGIS-style search over an instruction grammar. Each enumerated candidate is
// verified against the source expression through a real `smtlib2::Session`.
//
// A07: candidate materialization is now LAZY, cost-ordered, memoized and
// BOUNDED by ONE global budget shared across generation AND verification
// (see `CandidateStream` / `SharedBudget` / `enumerate` below). The eager
// recursive `generate()` that built full vectors at every cost split is gone.
//
// Truth contract (docs/02-semantic-facets.md, AGENTS.md §7, docs/06-verification.md):
//   - a candidate whose normalized term is syntactically identical to the
//     source term is equivalent by reflexivity of `=`; that is a complete
//     proof and is reported as `proved` without consulting the solver;
//   - every other candidate is checked with `(assert (not (= source candidate)))`:
//       * `sat`    => disproved (a concrete counterexample exists);
//       * `unsat`  => proved (the bounded solver discharged the negation);
//       * `unknown`=> inconclusive, never promoted to `proved`;
//   - a solver error or resource exhaustion is `unknown`, never a proof;
//   - the adapter never adopts a candidate: it only reports the checked
//     candidate together with its verification verdict.
//
// Why the structural-identity fast path exists: headstone/SMTLIB2 is an
// honestly bounded solver. It decides small QF_BV by enumeration and larger
// widths by bit-blasting into a bounded Boolean DPLL. For a 64-bit reflexive
// check `(not (= (bvadd x (_ bv1 64)) (bvadd x (_ bv1 64))))` the two identical
// adder circuits are built independently, so the DPLL exhausts its work budget
// and returns `unknown`, never `unsat` (see headstone/SMTLIB2/AGENTS.md). That
// `unknown` is the solver being incomplete, not evidence against equivalence;
// the reflexivity of `=` is an independent, sound proof.
#include "adapter.hpp"

#include <smtlib2/smtlib2.hpp>

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dynamo::adapter {
namespace {

constexpr std::string_view kEngine = "headstone/SMTLIB2";
constexpr std::size_t kDefaultMaxVariables = 65536;
constexpr std::size_t kDefaultMaxWork = 10000000;
// Hard ceiling on the number of work units shared by generation + verification.
// Bounds the whole search so enumeration can never be unbounded.
constexpr std::size_t kDefaultGlobalBudget = 200000;

struct Semantics {
    std::string smt_op;      // bvadd, bvsub, bvand, bvor, bvxor, bvshl, bvlshr
    bool immediate = false;  // reg_imm => right operand is an immediate literal
};

struct Contract {
    int bit_width = 0;
    std::vector<std::string> inputs;
    std::string source_term;                 // normalized SMT-LIB2 term
    std::vector<std::string> instructions;   // ordered grammar (mnemonics)
    std::map<std::string, Semantics> semantics; // mnemonic -> semantics
    std::vector<std::int64_t> immediates;
    int max_instructions = 0;
    int max_expression_depth = 0;
    std::size_t max_work = kDefaultMaxWork;
    // ONE global work budget shared by candidate generation AND verification.
    std::size_t global_budget = kDefaultGlobalBudget;
};

// Collapse runs of whitespace to single spaces so two spellings of the same
// SMT-LIB2 term compare equal. Structural identity is a sufficient (not
// necessary) condition for equivalence, so this is sound.
std::string normalize_term(std::string text)
{
    std::string out;
    out.reserve(text.size());
    bool in_space = false;
    for (const char c : text) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            in_space = true;
        } else {
            if (in_space && !out.empty())
                out.push_back(' ');
            out.push_back(c);
            in_space = false;
        }
    }
    return out;
}

std::string bv_literal(std::int64_t value, int width)
{
    return "(_ bv" + std::to_string(value) + " " + std::to_string(width) + ")";
}

[[noreturn]] void fail(const std::string &message)
{
    throw std::runtime_error("synthesis contract: " + message);
}

const Json::Value &require(const Json::Value &value, const char *key)
{
    if (!value.isObject() || !value.isMember(key))
        fail("missing required field '" + std::string(key) + "'");
    return value[key];
}

Contract parse_contract(const std::string &json)
{
    if (json.empty())
        fail("contract is empty");

    Json::CharReaderBuilder reader;
    Json::Value root;
    std::string errors;
    std::istringstream input(json);
    if (!Json::parseFromStream(reader, input, &root, &errors))
        fail("malformed JSON: " + errors);
    if (!root.isObject())
        fail("contract root must be an object");

    Contract contract;

    const Json::Value &equivalence = require(root, "equivalence");
    contract.bit_width = require(equivalence, "bit_width").asInt();
    if (contract.bit_width < 1)
        fail("'equivalence.bit_width' must be positive");
    contract.source_term = normalize_term(require(equivalence, "source").asString());
    if (contract.source_term.empty())
        fail("'equivalence.source' must be a nonempty SMT-LIB2 term");
    const Json::Value &inputs = require(equivalence, "inputs");
    if (!inputs.isArray() || inputs.empty())
        fail("'equivalence.inputs' must be a nonempty array");
    for (const auto &input : inputs)
        contract.inputs.push_back(input.asString());

    const Json::Value &instructions = require(root, "instructions");
    if (!instructions.isArray() || instructions.empty())
        fail("'instructions' must be a nonempty array");
    const Json::Value &semantics = require(root, "semantics");
    if (!semantics.isObject() || semantics.empty())
        fail("'semantics' must be a nonempty object");

    static const std::map<std::string, std::string> op_table{
        {"add", "bvadd"}, {"sub", "bvsub"}, {"and", "bvand"}, {"or", "bvor"},
        {"xor", "bvxor"}, {"shl", "bvshl"}, {"lshr", "bvlshr"},
    };
    for (const auto &mnemonic : instructions) {
        const std::string name = mnemonic.asString();
        if (name.empty() || !semantics.isMember(name))
            fail("'semantics' has no entry for instruction '" + name + "'");
        const Json::Value &entry = semantics[name];
        const std::string op = require(entry, "op").asString();
        const std::string kind = require(entry, "kind").asString();
        const auto found = op_table.find(op);
        if (found == op_table.end())
            fail("'semantics." + name + ".op' is not a supported operation");
        Semantics parsed;
        parsed.smt_op = found->second;
        if (kind == "reg_reg")
            parsed.immediate = false;
        else if (kind == "reg_imm")
            parsed.immediate = true;
        else
            fail("'semantics." + name + ".kind' must be 'reg_reg' or 'reg_imm'");
        contract.semantics.emplace(name, parsed);
        contract.instructions.push_back(name);
    }

    const Json::Value &bounds = require(root, "bounds");
    contract.max_instructions = require(bounds, "max_instructions").asInt();
    if (contract.max_instructions < 1)
        fail("'bounds.max_instructions' must be positive");
    contract.max_expression_depth = bounds.isMember("max_expression_depth")
                                        ? bounds["max_expression_depth"].asInt()
                                        : contract.max_instructions + 1;
    if (contract.max_expression_depth < 1)
        fail("'bounds.max_expression_depth' must be positive");
    if (bounds.isMember("max_work"))
        contract.max_work = bounds["max_work"].asUInt64();
    if (bounds.isMember("max_candidates")) {
        const auto cap = bounds["max_candidates"].asUInt64();
        if (cap > 0) contract.global_budget = cap;
    }

    if (root.isMember("immediates")) {
        if (!root["immediates"].isArray())
            fail("'immediates' must be an array");
        for (const auto &immediate : root["immediates"])
            contract.immediates.push_back(immediate.asInt64());
    }
    if (contract.immediates.empty())
        contract.immediates.push_back(0);

    return contract;
}

struct Expr {
    std::string smt;     // SMT-LIB2 bit-vector term
    std::string program; // human-readable rendering, e.g. "ADDI(x, 1)"
    int cost = 0;        // instruction count
    int depth = 1;       // expression-tree depth (leaf == 1)
};

// --------------------------------------------------------------------------
// LAZY, budgeted, memoized candidate enumeration (A07).
//
// The old `generate()` recursively MATERIALIZED a full std::vector<Expr> at
// every cost split (exponential, eagerly built before any candidate could be
// verified). It is replaced by:
//   * `enumerate` - a recursive GENERATOR that yields ONE Expr at a time via a
//     sink callback (no intermediate vector materialization); returning false
//     from the sink short-circuits the ENTIRE recursion immediately;
//   * `CandidateStream` - a lazy iterator whose `next()` pulls one candidate on
//     demand, building cost levels only as they are needed, memoizing by the
//     normalized-term hash (canonical dedup) and stopping when the shared
//     budget is exhausted;
//   * `SharedBudget` - ONE global work counter decremented by BOTH generation
//     (in CandidateStream) AND verification (in run_synthesis), so the resource
//     ceiling is enforced across the two together rather than separately.
// Enumeration order, the Expr/program construction, the verdict behaviour and
// the structural-reflexivity fast path are all preserved.
// --------------------------------------------------------------------------
struct SharedBudget {
    std::size_t remaining;
    std::size_t generated = 0;
    std::size_t verified = 0;
    explicit SharedBudget(std::size_t r) : remaining(r) {}
    bool take(std::size_t n = 1) {
        if (n > remaining) { remaining = 0; return false; }
        remaining -= n;
        return true;
    }
    bool exhausted() const { return remaining == 0; }
};

// Sink returns false to STOP generation (propagated through the recursion).
using ExprSink = std::function<bool(Expr)>;

// Yield-based recursive enumeration of register-valued expressions of exactly
// `cost` instructions and depth <= max_depth. reg_reg combines two register-
// valued subexpressions; reg_imm combines one subexpression with an immediate.
bool enumerate(const Contract &contract, int cost, int max_depth, const ExprSink &sink)
{
    if (max_depth < 1)
        return true;
    if (cost == 0) {
        for (const auto &input : contract.inputs)
            if (!sink(Expr{input, input, 0, 1}))
                return false;
        return true;
    }

    const int child_depth = max_depth - 1;
    for (const auto &mnemonic : contract.instructions) {
        const auto &entry = contract.semantics.at(mnemonic);
        if (!entry.immediate) {
            for (int left_cost = 0; left_cost <= cost - 1; ++left_cost) {
                const int right_cost = cost - 1 - left_cost;
                if (!enumerate(contract, left_cost, child_depth,
                               [&](const Expr &left) {
                                   return enumerate(contract, right_cost, child_depth,
                                                    [&](const Expr &right) {
                                                        Expr expr;
                                                        expr.smt = "(" + entry.smt_op + " " +
                                                                   left.smt + " " + right.smt + ")";
                                                        expr.program = mnemonic + "(" +
                                                                       left.program + ", " +
                                                                       right.program + ")";
                                                        expr.cost = cost;
                                                        expr.depth = 1 + std::max(left.depth, right.depth);
                                                        if (expr.depth > max_depth)
                                                            return true; // skip, keep going
                                                        return sink(std::move(expr));
                                                    });
                               }))
                    return false;
            }
        } else {
            if (!enumerate(contract, cost - 1, child_depth,
                           [&](const Expr &left) {
                               for (const auto immediate : contract.immediates) {
                                   Expr expr;
                                   expr.smt = "(" + entry.smt_op + " " + left.smt + " " +
                                              bv_literal(immediate, contract.bit_width) + ")";
                                   expr.program = mnemonic + "(" + left.program + ", " +
                                                  std::to_string(immediate) + ")";
                                   expr.cost = cost;
                                   expr.depth = left.depth + 1;
                                   if (expr.depth > max_depth)
                                       continue; // skip, keep going
                                   if (!sink(std::move(expr)))
                                       return false;
                               }
                               return true;
                           }))
                return false;
        }
    }
    return true;
}

// Lazy iterator: pulls ONE candidate at a time; builds cost levels on demand.
class CandidateStream {
public:
    CandidateStream(const Contract &contract, SharedBudget &budget)
        : contract_(contract), budget_(budget) {}

    std::optional<Expr> next()
    {
        while (pending_.empty()) {
            if (budget_.exhausted() || cost_ > contract_.max_instructions)
                return std::nullopt;
            // Build exactly ONE cost level on demand, bounded by the shared
            // budget (generation decrements the SAME counter as verification).
            enumerate(contract_, cost_, contract_.max_expression_depth,
                      [this](Expr expr) -> bool {
                          const std::string key = normalize_term(expr.smt);
                          if (!seen_.insert(key).second)
                              return true; // memoized canonical dedup
                          if (!budget_.take())
                              return false; // shared budget exhausted
                          ++budget_.generated;
                          pending_.push_back(std::move(expr));
                          return !budget_.exhausted();
                      });
            ++cost_;
        }
        Expr expr = std::move(pending_.front());
        pending_.pop_front();
        return expr;
    }

private:
    const Contract &contract_;
    SharedBudget &budget_;
    std::deque<Expr> pending_;
    std::unordered_set<std::string> seen_;
    int cost_ = 1;
};

std::optional<smtlib2::CheckResult> last_check(const std::vector<smtlib2::Response> &responses)
{
    std::optional<smtlib2::CheckResult> result;
    for (const auto &response : responses) {
        if (response.kind == smtlib2::ResponseKind::check_result)
            result = std::get<smtlib2::CheckResult>(response.payload);
    }
    return result;
}

// Run `(assert (not (= source candidate)))` through a real bounded Session.
// Returns the check-sat verdict; on `sat`, also captures a concrete
// counterexample assignment for the declared inputs.
smtlib2::CheckResult verify(const Contract &contract, const std::string &candidate_term,
                            std::string &counterexample)
{
    std::ostringstream script;
    script << "(set-option :produce-models true)\n";
    script << "(set-logic QF_BV)\n";
    for (const auto &input : contract.inputs)
        script << "(declare-const " << input << " (_ BitVec " << contract.bit_width << "))\n";
    script << "(assert (not (= " << contract.source_term << " " << candidate_term << ")))\n";
    script << "(check-sat)\n";

    smtlib2::SatLimits limits;
    limits.max_work = contract.max_work;
    smtlib2::Session session(contract.inputs.size() * static_cast<std::size_t>(contract.bit_width),
                             limits, smtlib2::LogicMode::compatibility,
                             smtlib2::SyntaxMode::compatible,
                             smtlib2::FileOutputPolicy::streams_only);

    const auto responses = session.execute(script.str());
    const auto check = last_check(responses);
    if (!check)
        return smtlib2::CheckResult::unknown;

    if (*check == smtlib2::CheckResult::sat) {
        // The wide model API covers arbitrary widths; the narrow API covers
        // widths <= 64. Both are populated by Session depending on the width.
        if (const auto &wide = session.last_wide_bv_result(); wide && !wide->model.empty()) {
            std::ostringstream text;
            for (const auto &binding : wide->model)
                text << binding.first << " = " << binding.second.to_string() << " ";
            counterexample = text.str();
        } else if (const auto &narrow = session.last_bv_result(); narrow && !narrow->model.empty()) {
            std::ostringstream text;
            for (const auto &binding : narrow->model)
                text << binding.first << " = " << std::to_string(binding.second) << " ";
            counterexample = text.str();
        }
    }
    return *check;
}

std::string json(const Json::Value &value)
{
    Json::StreamWriterBuilder writer;
    return Json::writeString(writer, value);
}

SynthesisResult proved(const Expr &candidate, long checked, std::string how)
{
    Json::Value program(Json::objectValue);
    program["program"] = candidate.program;
    program["expression"] = candidate.smt;
    program["instruction_count"] = candidate.cost;

    SynthesisResult outcome;
    outcome.verification = "proved";
    outcome.candidate_json = json(program);
    outcome.detail = "bounded synthesis enumerated " + std::to_string(checked) +
                     " candidate(s); " + candidate.program + " is verified equivalent to "
                     "the source expression (" + how + ")";
    outcome.engine = std::string(kEngine);
    return outcome;
}

} // namespace

SynthesisResult run_synthesis(const FacetRun &run)
{
    const Contract contract = parse_contract(run.contract_json);

    // ONE global budget shared by candidate generation AND candidate
    // verification. Both decrement `budget` below; when it is exhausted the
    // search stops and reports `unknown` (never a false proof).
    SharedBudget budget(contract.global_budget);
    CandidateStream stream(contract, budget);

    long checked = 0;
    long disproved = 0;

    while (auto candidate = stream.next()) {
        ++checked;

        // Structural identity: a term identical to the source denotes the
        // same function, so equivalence holds by reflexivity of `=`. This
        // sound fast path needs no solver and no extra budget.
        if (normalize_term(candidate->smt) == contract.source_term)
            return proved(*candidate, checked,
                          "syntactic identity with the source term "
                          "(reflexivity of '=')");

        // Solver verification consumes the SAME shared global budget.
        if (!budget.take())
            break;
        ++budget.verified;

        std::string counterexample;
        smtlib2::CheckResult result = smtlib2::CheckResult::unknown;
        try {
            result = verify(contract, candidate->smt, counterexample);
        } catch (const std::exception &) {
            result = smtlib2::CheckResult::unknown;
        }

        if (result == smtlib2::CheckResult::unsat)
            return proved(*candidate, checked,
                          "solver returned unsat for (not (= source candidate))");
        if (result == smtlib2::CheckResult::sat)
            ++disproved;
        // `unknown` is skipped: it is never promoted to a proof.
    }

    SynthesisResult outcome;
    outcome.verification = "unknown";
    outcome.candidate_json = "null";
    outcome.detail = "bounded lazy synthesis enumerated " + std::to_string(checked) +
                     " candidate(s) (generated=" + std::to_string(budget.generated) +
                     ", verified=" + std::to_string(budget.verified) +
                     ", shared budget=" + std::to_string(contract.global_budget) +
                     ") within max_instructions=" +
                     std::to_string(contract.max_instructions) + " (" +
                     std::to_string(disproved) + " disproved by counterexample); none was "
                     "verified equivalent to the source expression, and no candidate was adopted";
    outcome.engine = std::string(kEngine);
    return outcome;
}

} // namespace dynamo::adapter
