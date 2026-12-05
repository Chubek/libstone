#ifndef DYNAMO_SSA_SYNTHESIS_HPP
#define DYNAMO_SSA_SYNTHESIS_HPP

#include <dynamo/pipeline.hpp>
#include <dynamo/ssa.hpp>
#include <dynamo/synthesis_engine.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <span>

namespace dynamo {

struct SsaSynthesisSite {
    std::string block;
    std::size_t begin = 0;
    std::size_t end = 0;
    bool operator==(const SsaSynthesisSite &) const = default;
};

struct SsaSynthesisSlice {
    std::vector<SsaParameter> inputs;
    std::vector<SsaParameter> outputs;
    // In output order; variable inN denotes inputs[N]. All inputs are
    // universally quantified (there are no path assumptions).
    std::vector<sem::SemExpr> terms;
};

enum class SsaSynthesisMetric { size, latency, throughput, register_pressure };
using SsaSynthesisWeights = std::array<std::uint64_t, 4>;

struct SsaSynthesisCost {
    std::string target = "generic-ssa";
    SsaSynthesisMetric objective = SsaSynthesisMetric::size;
    // Default unit instruction weights. Clients can supply a target contract.
    std::map<std::string, SsaSynthesisWeights> operations{
        {"const", {1, 1, 1, 1}}, {"copy", {1, 1, 1, 1}},
        {"add", {1, 1, 1, 1}}, {"sub", {1, 1, 1, 1}}, {"mul", {1, 1, 1, 1}}
    };
};

struct SsaSynthesisProposal {
    std::vector<SsaInstruction> instructions;
};

enum class SsaSynthesisStatus {
    applied, invalid, unprofitable, proof_refused, no_candidate, budget_exhausted
};

struct SsaSynthesisResult {
    SsaSynthesisStatus status = SsaSynthesisStatus::invalid;
    std::string detail;
    std::optional<SsaProgram> candidate;
    std::vector<std::string> certificates;
    SsaSynthesisWeights source_cost{};
    SsaSynthesisWeights candidate_cost{};
    std::size_t work_units = 0;
    std::size_t counterexamples_reused = 0;
    bool cache_hit = false;
};

struct SsaSynthesisOptions {
    std::vector<sem::Op> grammar{sem::Op::Add, sem::Op::Sub, sem::Op::Mul};
    std::vector<long long> immediates{0, 1, -1};
    sem::Budget budget;
};

// Caller-owned, one entry. A pack of proposal bytes/instructions, not a
// capability or a replay authority. Do not share unsynchronized across calls.
struct SsaSynthesisCache {
    std::optional<Model> model;
    std::vector<std::string> key;
    SsaSynthesisProposal proposal;
};

namespace ssa_synthesis_detail {

namespace strict = sem::a10::strict;
using sem::Op;
using sem::SemExpr;
using sem::json::J;
using Instructions = std::span<const SsaInstruction>;

inline constexpr std::size_t max_window = 32;
inline constexpr std::size_t max_term_nodes = 127;
inline constexpr std::size_t replay_work = strict::kMaxPolynomialWork + 4 * max_term_nodes;
inline constexpr std::uint64_t max_weight = 1000000000;
inline constexpr std::array<std::string_view, 4> metric_names{
    "size", "latency", "throughput", "register_pressure"
};
inline constexpr std::array<const char *, 5> ssa_ops{"const", "copy", "add", "sub", "mul"};

[[noreturn]] inline void refuse(std::string_view reason) {
    throw std::invalid_argument(std::string(reason));
}

inline std::optional<Op> arithmetic(std::string_view op) {
    if (op == "add") return Op::Add;
    if (op == "sub") return Op::Sub;
    if (op == "mul") return Op::Mul;
    return std::nullopt;
}

inline unsigned width_of(std::string_view type) {
    if (type == "i1") return 1;
    if (type == "i8") return 8;
    if (type == "i16") return 16;
    if (type == "i32") return 32;
    if (type == "i64") return 64;
    refuse("unsupported synthesis type");
}

inline bool fits_literal(long long number, unsigned width) {
    if (width == 64) return true;
    if (width == 1) return number == 0 || number == 1;
    const auto bound = 1LL << (width - 1);
    return number >= -bound && number < bound;
}

inline bool valid_id(std::string_view id) {
    return !id.empty() && id.size() <= 256 && id.find('\0') == std::string_view::npos;
}

// Bound nesting before entering the shared recursive JSON parser. The parser
// still owns all lexical and structural validation.
inline J parse_document(std::string_view text) {
    if (text.size() > 32768) refuse("synthesis document exceeds 32 KiB");
    unsigned depth = 0;
    bool quoted = false;
    bool escaped = false;
    for (char c : text) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') quoted = false;
        } else if (c == '"') {
            quoted = true;
        } else if (c == '{' || c == '[') {
            if (++depth > 8) refuse("synthesis document is too deeply nested");
        } else if ((c == '}' || c == ']') && depth > 0) {
            --depth;
        }
    }
    return sem::json::parse(text);
}

inline void fields(const J &obj, std::initializer_list<std::string_view> names) {
    if (obj.k != J::K::Obj || obj.obj.size() != names.size())
        refuse("unexpected synthesis document fields");
    for (const auto name : names)
        if (!obj.get(std::string(name))) refuse("missing field in synthesis document");
}

inline void validate_cost(const SsaSynthesisCost &cost) {
    if (!valid_id(cost.target) || static_cast<unsigned>(cost.objective) >= metric_names.size() ||
        cost.operations.size() != ssa_ops.size())
        refuse("invalid synthesis cost table");
    for (const auto *op : ssa_ops) {
        const auto found = cost.operations.find(op);
        if (found == cost.operations.end() ||
            std::ranges::any_of(found->second, [](auto n) { return n > max_weight; }))
            refuse("missing operation or excessive weight in synthesis cost table");
    }
}

inline SsaSynthesisWeights cost_of(const SsaSynthesisCost &cost, Instructions code) {
    SsaSynthesisWeights total{};
    for (const auto &inst : code) {
        const auto &weights = cost.operations.at(inst.op);
        for (std::size_t i = 0; i < total.size(); ++i) total[i] += weights[i];
    }
    return total;
}

struct Window {
    std::size_t block_index;
    Instructions instructions;
    std::map<std::string, std::string> definitions;
    SsaSynthesisSlice slice;
    std::string type;
    unsigned width;
};

struct Term {
    SemExpr expr;
    std::size_t nodes;
};

// Independently reconstruct terms from the candidate's actual SSA records.
// The only initial scope is the extracted, typed live-in interface.
inline std::vector<SemExpr> lower(Instructions code, const Window &window) {
    if (code.empty() || code.size() > max_window) refuse("invalid synthesis window length");
    std::map<std::string, Term> terms;
    for (std::size_t i = 0; i < window.slice.inputs.size(); ++i)
        terms.emplace(window.slice.inputs[i].id, Term{sem::e_var("in" + std::to_string(i),
                                                               window.width), 1});
    const auto operand = [&](const SsaOperand &arg) -> Term {
        if (const auto *id = std::get_if<std::string>(&arg.value)) {
            if (!valid_id(*id) || !arg.type.empty() || !terms.contains(*id))
                refuse("synthesis operand is not a live-in or earlier definition");
            return terms.at(*id);
        }
        const auto number = std::get<std::int64_t>(arg.value);
        if (arg.type != window.type || !fits_literal(number, window.width))
            refuse("synthesis immediate does not fit the slice type");
        return {sem::e_const(number, window.width), 1};
    };
    for (const auto &inst : code) {
        if (!inst.result || !valid_id(*inst.result) || inst.type != window.type ||
            !inst.targets.empty() || !inst.incoming.empty() || terms.contains(*inst.result))
            refuse("invalid result, type or control edge in synthesis instruction");
        const auto op = arithmetic(inst.op);
        if (op && inst.args.size() == 2) {
            auto left = operand(inst.args[0]);
            auto right = operand(inst.args[1]);
            const auto nodes = 1 + left.nodes + right.nodes;
            if (nodes > max_term_nodes) refuse("synthesis term expansion exceeds node limit");
            terms.emplace(*inst.result, Term{
                sem::e_bin(*op, std::move(left.expr), std::move(right.expr)), nodes});
        } else if (inst.args.size() == 1 && (inst.op == "copy" ||
                   (inst.op == "const" && std::holds_alternative<std::int64_t>(inst.args[0].value)))) {
            terms.emplace(*inst.result, operand(inst.args[0]));
        } else {
            refuse("unsupported operation or arity in synthesis window");
        }
    }
    std::vector<SemExpr> outputs;
    for (const auto &output : window.slice.outputs) {
        if (!terms.contains(output.id)) refuse("replacement does not define every live-out");
        outputs.push_back(terms.at(output.id).expr);
    }
    return outputs;
}

inline Window extract(const Model &model, const SsaProgram &program, const SsaSynthesisSite &site) {
    if (!verify_ssa_program(model, program).empty()) refuse("source failed SSA verification");
    const auto block = std::ranges::find(program.blocks, site.block, &SsaBlock::id);
    if (block == program.blocks.end() || site.begin >= site.end ||
        site.end > block->instructions.size() || site.end - site.begin > max_window)
        refuse("invalid synthesis site");
    const auto code = Instructions(block->instructions).subspan(site.begin, site.end - site.begin);
    if (!code.front().type) refuse("synthesis requires a value-producing instruction");
    Window window{static_cast<std::size_t>(block - program.blocks.begin()), code, {}, {},
                  *code.front().type, width_of(*code.front().type)};
    std::set<std::string> defined_here;
    for (const auto &inst : code) {
        if (!inst.result || inst.type != window.type ||
            (!arithmetic(inst.op) && inst.op != "const" && inst.op != "copy"))
            refuse("synthesis site crosses a control/effect barrier or a type boundary");
        defined_here.insert(*inst.result);
    }
    for (const auto &param : program.parameters)
        window.definitions.emplace(param.id, param.type);
    std::set<std::string> used_outside;
    const auto outside_use = [&](const SsaOperand &arg) {
        if (const auto *id = std::get_if<std::string>(&arg.value); id && defined_here.contains(*id))
            used_outside.insert(*id);
    };
    for (const auto &b : program.blocks) {
        for (std::size_t index = 0; index < b.instructions.size(); ++index) {
            const auto &inst = b.instructions[index];
            if (inst.result) window.definitions.emplace(*inst.result, *inst.type);
            if (&b == &*block && site.begin <= index && index < site.end) continue;
            for (const auto &arg : inst.args) outside_use(arg);
            for (const auto &incoming : inst.incoming) outside_use(incoming.value);
        }
    }
    std::set<std::string> input_ids;
    for (const auto &inst : code) {
        if (used_outside.contains(*inst.result))
            window.slice.outputs.push_back({*inst.result, *inst.type});
        for (const auto &arg : inst.args) {
            if (const auto *id = std::get_if<std::string>(&arg.value); id && !defined_here.contains(*id))
                input_ids.insert(*id);
        }
    }
    if (input_ids.size() > strict::kMaxDomainVars || window.slice.outputs.empty() ||
        window.slice.outputs.size() > strict::kMaxDomainVars)
        refuse("synthesis requires at most four live-ins and between one and four live-outs");
    for (const auto &id : input_ids) {
        if (!valid_id(id) || window.definitions.at(id) != window.type)
            refuse("invalid or mixed-width synthesis live-in");
        window.slice.inputs.push_back({id, window.type});
    }
    window.slice.terms = lower(code, window);
    return window;
}

inline std::string prove(const Window &window, std::size_t output, const SemExpr &candidate,
                         std::string &why, const std::string *expected = nullptr) {
    strict::ReplayCertificate cert;
    cert.obligation = "ssa-live-out-" + std::to_string(output);
    cert.kind = "equivalence";
    cert.scheme = strict::Scheme::Polynomial;
    cert.solver = strict::scheme_name(cert.scheme);
    cert.domain.width = window.width;
    for (std::size_t i = 0; i < window.slice.inputs.size(); ++i)
        cert.domain.variables.push_back("in" + std::to_string(i));
    cert.lhs = sem::expr_to_sexp(window.slice.terms[output]);
    cert.rhs = sem::expr_to_sexp(candidate);
    cert.source_hash = strict::semantics_hash(cert.lhs);
    cert.target_hash = strict::semantics_hash(cert.rhs);
    std::string bytes = cert.to_json();
    if (expected && *expected != bytes) {
        why = "saved certificate does not bind the reconstructed obligation";
        return {};
    }
    const auto replay = strict::auth::replay({bytes, cert.obligation, cert.kind,
                                             cert.source_hash, cert.target_hash,
                                             cert.lhs, cert.rhs, cert.domain});
    if (!replay.verified()) {
        why = replay.reason;
        return {};
    }
    return bytes;
}

inline SsaSynthesisResult check(const Model &model, const SsaProgram &source,
                               const SsaSynthesisSite &site, const Window &window,
                               const SsaSynthesisProposal &proposal, const SsaSynthesisCost &cost,
                               const std::vector<std::string> *saved = nullptr) {
    SsaSynthesisResult result;
    const auto terms = lower(proposal.instructions, window);
    const auto objective = static_cast<unsigned>(cost.objective);
    result.source_cost = cost_of(cost, window.instructions);
    result.candidate_cost = cost_of(cost, proposal.instructions);
    if (result.candidate_cost[objective] >= result.source_cost[objective]) {
        result.status = SsaSynthesisStatus::unprofitable;
        result.detail = "replacement does not strictly improve the selected objective";
        return result;
    }
    SsaProgram candidate = source;
    auto &code = candidate.blocks[window.block_index].instructions;
    code.erase(code.begin() + site.begin, code.begin() + site.end);
    code.insert(code.begin() + site.begin, proposal.instructions.begin(), proposal.instructions.end());
    if (!verify_ssa_program(model, candidate).empty())
        refuse("reinserted candidate failed SSA verification");

    if (saved && saved->size() != terms.size())
        refuse("saved certificate count does not match the live-outs");
    std::vector<std::string> certificates;
    for (std::size_t i = 0; i < terms.size(); ++i) {
        auto evidence = prove(window, i, terms[i], result.detail, saved ? &saved->at(i) : nullptr);
        if (evidence.empty()) {
            result.status = SsaSynthesisStatus::proof_refused;
            return result;
        }
        certificates.push_back(std::move(evidence));
    }
    result.status = SsaSynthesisStatus::applied;
    result.candidate = std::move(candidate);
    result.certificates = std::move(certificates);
    result.detail = "profitable replacement proved for every live-out";
    return result;
}

inline SsaSynthesisResult invalid(const std::invalid_argument &error) {
    SsaSynthesisResult result;
    result.detail = error.what();
    return result;
}

} // namespace ssa_synthesis_detail

// Throws std::invalid_argument if this site cannot be extracted.
inline SsaSynthesisSlice extract_ssa_synthesis_slice(const Model &model, const SsaProgram &program,
                                                     const SsaSynthesisSite &site) {
    return ssa_synthesis_detail::extract(model, program, site).slice;
}

// The same gate is used for generated, offline and cached proposals. Optional
// saved certificates must name the exact terms re-derived here and are replayed.
inline SsaSynthesisResult check_ssa_synthesis(const Model &model, const SsaProgram &source,
                                            const SsaSynthesisSite &site,
                                            const SsaSynthesisProposal &proposal,
                                            const SsaSynthesisCost &cost = {},
                                            const std::vector<std::string> *saved = nullptr) {
    using namespace ssa_synthesis_detail;
    try {
        validate_cost(cost);
        return check(model, source, site, extract(model, source, site), proposal, cost, saved);
    } catch (const std::invalid_argument &error) {
        return invalid(error);
    }
}

inline SsaSynthesisCost parse_ssa_synthesis_cost(std::string_view text) {
    using namespace ssa_synthesis_detail;
    const auto doc = parse_document(text);
    fields(doc, {"protocol", "target", "objective", "operations"});
    if (doc.str("protocol") != "dynamo.ssa-synthesis-cost/v1")
        refuse("unsupported synthesis cost protocol");
    SsaSynthesisCost cost;
    cost.target = doc.str("target");
    const auto objective = doc.str("objective");
    const auto metric = std::ranges::find(metric_names, objective);
    if (metric == metric_names.end()) refuse("unknown synthesis cost objective");
    cost.objective = static_cast<SsaSynthesisMetric>(metric - metric_names.begin());
    const auto &ops = *doc.get("operations");
    fields(ops, {"const", "copy", "add", "sub", "mul"});
    for (const auto *name : ssa_ops) {
        const auto &weights = *ops.get(name);
        fields(weights, {"size", "latency", "throughput", "register_pressure"});
        for (std::size_t i = 0; i < metric_names.size(); ++i) {
            const auto &weight = *weights.get(std::string(metric_names[i]));
            if (weight.k != J::K::Int || weight.i < 0 ||
                static_cast<std::uint64_t>(weight.i) > max_weight)
                refuse("invalid synthesis cost weight");
            cost.operations.at(name)[i] = static_cast<std::uint64_t>(weight.i);
        }
    }
    validate_cost(cost);
    return cost;
}

inline SsaSynthesisProposal parse_ssa_synthesis_proposal(std::string_view text) {
    using namespace ssa_synthesis_detail;
    const auto doc = parse_document(text);
    fields(doc, {"protocol", "instructions"});
    if (doc.str("protocol") != "dynamo.ssa-synthesis-proposal/v1")
        refuse("unsupported synthesis proposal protocol");
    const auto *instructions = doc.array("instructions");
    if (!instructions || instructions->empty() || instructions->size() > max_window)
        refuse("invalid synthesis proposal length");
    SsaSynthesisProposal proposal;
    for (const auto &record : *instructions) {
        fields(record, {"op", "result", "type", "args"});
        SsaInstruction inst{record.str("op"), record.str("result"), record.str("type"), {}, {}, {}};
        const auto width = width_of(*inst.type);
        const auto *args = record.array("args");
        const auto op = arithmetic(inst.op);
        if (!valid_id(*inst.result) || !args || args->size() != (op ? 2 : 1) ||
            (!op && inst.op != "copy" && inst.op != "const"))
            refuse("invalid synthesis proposal instruction");
        for (const auto &arg : *args) {
            if (arg.k == J::K::Int && fits_literal(arg.i, width))
                inst.args.push_back({static_cast<std::int64_t>(arg.i), *inst.type});
            else if (inst.op != "const" && arg.k == J::K::Str && valid_id(arg.s))
                inst.args.push_back({arg.s, {}});
            else
                refuse("invalid synthesis proposal operand");
        }
        proposal.instructions.push_back(std::move(inst));
    }
    return proposal;
}

namespace ssa_synthesis_detail {

inline const char *arithmetic_name(Op op) {
    if (op == Op::Add) return "add";
    if (op == Op::Sub) return "sub";
    if (op == Op::Mul) return "mul";
    refuse("synthesis grammar admits only add, sub and mul productions");
}

inline std::uint64_t expression_cost(const SemExpr &expr, const SsaSynthesisCost &cost,
                                     bool root = true) {
    const auto index = static_cast<unsigned>(cost.objective);
    if (expr.op == Op::Var) return root ? cost.operations.at("copy")[index] : 0;
    if (expr.op == Op::Const) return root ? cost.operations.at("const")[index] : 0;
    return cost.operations.at(arithmetic_name(expr.op))[index] +
           expression_cost(expr.args[0], cost, false) + expression_cost(expr.args[1], cost, false);
}

class Materialize {
public:
    explicit Materialize(const Window &window) : window_(window) {}

    SsaSynthesisProposal run(const std::vector<SemExpr> &terms) {
        for (std::size_t i = 0; i < terms.size(); ++i)
            emit(terms[i], window_.slice.outputs[i].id);
        return std::move(proposal_);
    }

private:
    SsaOperand operand(const SemExpr &expr) {
        if (expr.op == Op::Var) {
            const auto index = static_cast<std::size_t>(expr.name.back() - '0');
            return {window_.slice.inputs.at(index).id, {}};
        }
        if (expr.op == Op::Const) return {static_cast<std::int64_t>(expr.imm), window_.type};
        auto key = sem::expr_to_sexp(expr);
        const auto found = expressions_.find(key);
        if (found != expressions_.end()) return {found->second, {}};
        std::string id;
        do {
            id = "dynamo_synth_" + std::to_string(next_id_++);
        } while (window_.definitions.contains(id));
        emit(expr, id);
        return {std::move(id), {}};
    }

    void emit(const SemExpr &expr, const std::string &id) {
        SsaInstruction inst{"", id, window_.type, {}, {}, {}};
        auto key = sem::expr_to_sexp(expr);
        const auto known = expressions_.find(key);
        if (known != expressions_.end()) {
            inst.op = "copy";
            inst.args = {{known->second, {}}};
        } else if (expr.op == Op::Const || expr.op == Op::Var) {
            inst.op = expr.op == Op::Const ? "const" : "copy";
            inst.args.push_back(operand(expr));
        } else {
            inst.op = arithmetic_name(expr.op);
            inst.args = {operand(expr.args[0]), operand(expr.args[1])};
        }
        expressions_.try_emplace(std::move(key), id);
        proposal_.instructions.push_back(std::move(inst));
    }

    const Window &window_;
    SsaSynthesisProposal proposal_;
    std::map<std::string, std::string> expressions_;
    std::size_t next_id_ = 0;
};

inline std::vector<std::string> cache_key(const SsaSynthesisSite &site, const Window &window,
                                         const SsaSynthesisCost &cost, const SsaSynthesisOptions &options) {
    std::vector<std::string> key{"dynamo.ssa-synthesis-cache/v1", "all-live-ins",
        strict::kPolynomialScheme, std::to_string(strict::kMaxPolynomialWork),
        site.block, std::to_string(site.begin), std::to_string(site.end), window.type,
        cost.target, std::string(metric_names[static_cast<unsigned>(cost.objective)]),
        options.budget.to_string(), std::to_string(options.grammar.size())};
    for (auto op : options.grammar) key.push_back(arithmetic_name(op));
    key.push_back(std::to_string(options.immediates.size()));
    for (auto value : options.immediates) key.push_back(std::to_string(value));
    for (const auto &[op, weights] : cost.operations) {
        key.push_back(op);
        for (auto value : weights) key.push_back(std::to_string(value));
    }
    key.push_back(std::to_string(window.slice.inputs.size()));
    for (const auto &input : window.slice.inputs) key.push_back(input.id);
    key.push_back(std::to_string(window.slice.outputs.size()));
    for (const auto &output : window.slice.outputs) key.push_back(output.id);
    for (const auto &inst : window.instructions) {
        key.push_back(inst.op);
        key.push_back(*inst.result);
        for (const auto &arg : inst.args) {
            if (const auto *id = std::get_if<std::string>(&arg.value))
                key.push_back("ref:" + *id);
            else
                key.push_back("imm:" + std::to_string(std::get<std::int64_t>(arg.value)));
        }
    }
    return key;
}

// Materialization may retain an unchanged output or share its subterms, so the
// cache is allowed the source window's operators and literals as well.
inline bool cache_grammar(const Window &window, const SsaSynthesisOptions &options,
                          const SsaSynthesisProposal &proposal) {
    if (proposal.instructions.size() > max_window) return false;
    std::set<Op> allowed(options.grammar.begin(), options.grammar.end());
    std::set<long long> literals(options.immediates.begin(), options.immediates.end());
    for (const auto &inst : window.instructions) {
        if (const auto op = arithmetic(inst.op)) allowed.insert(*op);
        for (const auto &arg : inst.args)
            if (const auto *n = std::get_if<std::int64_t>(&arg.value)) literals.insert(*n);
    }
    return std::ranges::all_of(proposal.instructions, [&](const SsaInstruction &inst) {
        const auto op = arithmetic(inst.op);
        if ((op && !allowed.contains(*op)) || inst.args.size() > 2) return false;
        return std::ranges::all_of(inst.args, [&](const SsaOperand &arg) {
            const auto *n = std::get_if<std::int64_t>(&arg.value);
            return !n || literals.contains(*n);
        });
    });
}

} // namespace ssa_synthesis_detail

inline SsaSynthesisResult synthesize_ssa_slice(const Model &model, const SsaProgram &source,
                                               const SsaSynthesisSite &site,
                                               const SsaSynthesisOptions &options = {},
                                               const SsaSynthesisCost &cost = {},
                                               SsaSynthesisCache *cache = nullptr) {
    using namespace ssa_synthesis_detail;
    using namespace sem::a07;
    try {
        validate_cost(cost);
        const auto window = extract(model, source, site);
        if (options.grammar.size() > 3 || options.immediates.size() > 16)
            refuse("synthesis grammar or literal catalogue exceeds its limit");
        auto policy = options;
        std::ranges::sort(policy.grammar);
        const auto duplicates = std::ranges::unique(policy.grammar);
        policy.grammar.erase(duplicates.begin(), duplicates.end());
        for (auto op : policy.grammar) (void)arithmetic_name(op);
        std::ranges::sort(policy.immediates);
        const auto repeated = std::ranges::unique(policy.immediates);
        policy.immediates.erase(repeated.begin(), repeated.end());
        std::erase_if(policy.immediates, [&](auto value) { return !fits_literal(value, window.width); });
        const auto key = cache ? cache_key(site, window, cost, policy) : std::vector<std::string>{};
        BudgetLedger ledger(policy.budget);
        const auto release_work = replay_work * window.slice.outputs.size();
        if (cache && cache->model && &cache->model->operations() == &model.operations() &&
            cache->key == key) {
            // Treat a stale or mutated entry as a failed proposal and continue searching.
            try {
                if (cache_grammar(window, policy, cache->proposal) && ledger.spend(release_work)) {
                    auto result = check(model, source, site, window, cache->proposal, cost);
                    if (result.candidate) {
                        result.cache_hit = true;
                        result.work_units = ledger.spent;
                        return result;
                    }
                }
            } catch (const std::invalid_argument &) {
                // A stale temporary can now collide with a definition elsewhere.
            }
            *cache = {};
        }

        SsaSynthesisResult result;
        auto chosen = window.slice.terms;
        bool improved = false;
        bool limited = false;
        for (std::size_t i = 0; i < chosen.size() && !ledger.exhausted(); ++i) {
            const auto &target = window.slice.terms[i];
            // The common ledger covers materialized terms, samples and a
            // conservative reservation for each independently replayed proof.
            const SynthRequest request{target, policy.grammar, policy.immediates,
                                       window.width, policy.budget};
            CandidateStream stream(request, ledger);
            EquivalenceVerifier verifier(target, ledger);
            const auto baseline = expression_cost(target, cost);
            while (const auto candidate = stream.next()) {
                if (node_count(*candidate) > max_term_nodes ||
                    expression_cost(*candidate, cost) >= baseline)
                    continue;
                std::string reason;
                if (verifier.check(*candidate, reason) == EquivalenceVerifier::Check::Disproved)
                    continue;
                if (!ledger.spend(replay_work)) break;
                if (prove(window, i, *candidate, reason).empty()) continue;
                chosen[i] = *candidate;
                improved = true;
                break;
            }
            result.counterexamples_reused += verifier.reuse_skips();
            limited |= stream.budget_limited();
        }
        if (improved && ledger.spend(release_work)) {
            auto proposal = Materialize(window).run(chosen);
            if (proposal.instructions.size() <= max_window) {
                auto checked = check(model, source, site, window, proposal, cost);
                if (checked.candidate) {
                    if (cache) *cache = {model, key, std::move(proposal)};
                    checked.work_units = ledger.spent;
                    checked.counterexamples_reused = result.counterexamples_reused;
                    return checked;
                }
            }
        }
        result.status = limited || ledger.exhausted() ? SsaSynthesisStatus::budget_exhausted
                                                      : SsaSynthesisStatus::no_candidate;
        result.detail = "bounded search ended without a checked improvement";
        result.work_units = ledger.spent;
        return result;
    } catch (const std::invalid_argument &error) {
        return invalid(error);
    }
}

} // namespace dynamo

#endif
