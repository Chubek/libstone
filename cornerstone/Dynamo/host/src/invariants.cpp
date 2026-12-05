#include <dynamo/invariants.hpp>

#include "json_integer.hpp"
#include "lua_invariant.hpp"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <stdexcept>

namespace dynamo {
namespace {

bool baseline(std::string_view name) {
    return name == "single_assignment" || name == "dominance" ||
           name == "type_consistency" || name == "valid_control_flow";
}

bool size_predicate(std::string_view kind) {
    return kind == "max_blocks" || kind == "max_instructions";
}

bool known(std::string_view kind) {
    return size_predicate(kind) || kind == "every_parameter_used" || kind == "every_value_used" ||
           kind == "every_block_reachable" || kind == "single_return_block" ||
           kind == "uniform_return_width" || kind == "acyclic_control_flow";
}

[[noreturn]] void malformed(const std::string &message) {
    throw std::invalid_argument("invariants: " + message);
}

void text(std::string_view value, const std::string &path) {
    if (value.empty() || value.find('\0') != std::string_view::npos)
        malformed(path + " must be nonempty text without NUL");
}

void members(const Json::Value &value, const std::string &path,
             std::initializer_list<std::string_view> required,
             std::initializer_list<std::string_view> optional = {}) {
    if (!value.isObject()) malformed(path + " must be an object");
    for (const auto &key : value.getMemberNames()) {
        if (std::ranges::find(required, key) == required.end() &&
            std::ranges::find(optional, key) == optional.end())
            malformed(path + ": unexpected member " + key);
    }
    for (const auto key : required)
        if (!value.isMember(std::string(key))) malformed(path + ": missing " + std::string(key));
}

std::string read_text(const Json::Value &value, const std::string &path) {
    if (!value.isString()) malformed(path + " must be a string");
    auto result = value.asString();
    text(result, path);
    return result;
}

void check_entry_count(std::size_t count) {
    if (count > detail::input_limit::nodes)
        detail::reject_input(detail::input_code::too_large,
                             "invariants: invariants exceeds the limit of " +
                                 detail::describe_limit(detail::input_limit::nodes) + " entries");
}

void contract_shape(const InvariantsContract &contract) {
    text(contract.ir, "ir");
    check_entry_count(contract.invariants.size());
    std::set<std::string> labels;
    for (const auto &entry : contract.invariants) {
        text(entry.name, "name");
        text(entry.kind, "kind");
        if (!labels.insert(entry.name).second) malformed("duplicate name '" + entry.name + "'");
        if (baseline(entry.name)) malformed("reserved baseline name '" + entry.name + "'");
        if (entry.value && *entry.value < 0) malformed(entry.name + ": params.value must be nonnegative");
        if (size_predicate(entry.kind) && !entry.value)
            malformed(entry.name + ": " + entry.kind + " requires params.value");
        if (known(entry.kind) && !size_predicate(entry.kind) && entry.value)
            malformed(entry.name + ": " + entry.kind + " does not accept params.value");
        if (entry.kind == "lua_predicate") {
            if (!entry.source || entry.source->empty() || entry.source->find('\0') != std::string::npos)
                malformed(entry.name + ": lua_predicate requires nonempty params.source without NUL");
            if (entry.value) malformed(entry.name + ": lua_predicate does not accept params.value");
        } else if (entry.source) {
            malformed(entry.name + ": " + entry.kind + " does not accept params.source");
        }
    }
}

// All records below are built only after structural SSA verification succeeds.
struct Facts {
    std::size_t instructions = 0;
    std::set<std::string> used;
    std::map<std::string, std::string> types;
    std::map<std::string, std::vector<std::string>> edges;
    std::set<std::string> reachable;
    std::set<std::string> return_types;
    std::size_t returns = 0;
    bool cyclic = false;

    explicit Facts(const SsaProgram &program) {
        for (const auto &parameter : program.parameters) types.emplace(parameter.id, parameter.type);
        for (const auto &block : program.blocks) {
            instructions += block.instructions.size();
            edges.emplace(block.id, block.instructions.back().targets);
            for (const auto &inst : block.instructions) {
                if (inst.result) types.emplace(*inst.result, *inst.type);
                for (const auto &operand : inst.args) use(operand);
                for (const auto &input : inst.incoming) use(input.value);
            }
        }
        for (const auto &block : program.blocks) {
            const auto &last = block.instructions.back();
            if (last.op == "ret") {
                ++returns;
                if (last.args.empty()) return_types.insert("void");
                else if (const auto *name = std::get_if<std::string>(&last.args[0].value))
                    return_types.insert(types.at(*name));
                else return_types.insert(last.args[0].type);
            }
        }
        std::vector<std::string> pending{program.entry};
        while (!pending.empty()) {
            auto id = std::move(pending.back());
            pending.pop_back();
            if (reachable.insert(id).second)
                for (const auto &target : edges.at(id)) pending.push_back(target);
        }
        // Kahn's algorithm includes disconnected components and self-loops.
        std::map<std::string, std::size_t> indegree;
        for (const auto &[id, targets] : edges) indegree.emplace(id, 0);
        for (const auto &[id, targets] : edges)
            for (const auto &target : targets) ++indegree.at(target);
        for (const auto &[id, degree] : indegree)
            if (!degree) pending.push_back(id);
        std::size_t visited = 0;
        while (!pending.empty()) {
            auto id = std::move(pending.back());
            pending.pop_back();
            ++visited;
            for (const auto &target : edges.at(id))
                if (--indegree.at(target) == 0) pending.push_back(target);
        }
        cyclic = visited != edges.size();
    }

    void use(const SsaOperand &operand) {
        if (const auto *name = std::get_if<std::string>(&operand.value)) used.insert(*name);
    }
};

std::pair<bool, std::string> predicate(const SsaProgram &program, const Facts &facts,
                                      const Invariant &entry) {
    const auto &kind = entry.kind;
    if (size_predicate(kind)) {
        const auto count = kind == "max_blocks" ? program.blocks.size() : facts.instructions;
        return {count <= static_cast<std::uint64_t>(*entry.value),
                std::to_string(count) + (kind == "max_blocks" ? " blocks" : " instructions") +
                    "; maximum " + std::to_string(*entry.value)};
    }
    if (kind == "every_parameter_used") {
        for (const auto &parameter : program.parameters)
            if (!facts.used.contains(parameter.id)) return {false, "unused parameter '" + parameter.id + "'"};
        return {true, "every parameter has a syntactic use"};
    }
    if (kind == "every_value_used") {
        for (const auto &block : program.blocks)
            for (const auto &inst : block.instructions)
                if (inst.result && !facts.used.contains(*inst.result))
                    return {false, "unused pure definition '" + *inst.result + "' in block '" + block.id + "'"};
        return {true, "every pure definition has a syntactic use; terminators and parameters exempt"};
    }
    if (kind == "every_block_reachable") {
        for (const auto &block : program.blocks)
            if (!facts.reachable.contains(block.id)) return {false, "unreachable block '" + block.id + "'"};
        return {true, "every block is structurally reachable from entry '" + program.entry + "'"};
    }
    if (kind == "single_return_block")
        return {facts.returns == 1, std::to_string(facts.returns) + " return blocks; expected exactly one"};
    if (kind == "uniform_return_width") {
        if (!facts.returns) return {false, "no return blocks; at least one is required"};
        if (facts.return_types.size() != 1) return {false, "return widths differ (void counts as width zero)"};
        return {true, "all return blocks have width " + *facts.return_types.begin()};
    }
    if (kind == "acyclic_control_flow")
        return {!facts.cyclic, facts.cyclic ? "control-flow graph contains a directed cycle"
                                           : "entire control-flow graph is acyclic"};
    throw std::logic_error("unhandled invariant kind: " + kind);
}

} // namespace

InvariantsContract parse_invariants_contract(std::string_view json) {
    Json::Value root;
    try {
        root = detail::json_document(json, "invariants contract");
    } catch (const InputRejected &error) {
        if (error.code() == detail::input_code::malformed_json &&
            (json.empty() || json.find('\0') != std::string_view::npos))
            detail::reject_input(error.code(), "invariants: invalid JSON input");
        detail::reject_input(error.code(), "invariants: " + error.message());
    }
    members(root, "$", {"protocol", "ir", "invariants"});
    if (read_text(root["protocol"], "protocol") != "dynamo.invariants.v1")
        malformed("expected dynamo.invariants.v1");
    InvariantsContract contract{read_text(root["ir"], "ir"), {}};
    if (!root["invariants"].isArray()) malformed("invariants must be an array");
    check_entry_count(root["invariants"].size());
    contract.invariants.reserve(root["invariants"].size());
    for (Json::ArrayIndex i = 0; i < root["invariants"].size(); ++i) {
        const auto path = "invariants[" + std::to_string(i) + "]";
        const auto &item = root["invariants"][i];
        members(item, path, {"name", "kind"}, {"params"});
        Invariant entry{read_text(item["name"], path + ".name"),
                        read_text(item["kind"], path + ".kind"), {}};
        if (item.isMember("params")) {
            const auto &params = item["params"];
            members(params, path + ".params", {}, {"value", "source"});
            if (params.isMember("value")) {
                entry.value = detail::json_integer(params["value"], json);
                if (!entry.value) malformed(path + ".params.value must be a signed 64-bit JSON integer");
            }
            if (params.isMember("source"))
                entry.source = read_text(params["source"], path + ".params.source");
        }
        contract.invariants.push_back(std::move(entry));
    }
    contract_shape(contract);
    return contract;
}

void validate_invariants_contract(const Model &model, const InvariantsContract &contract) {
    contract_shape(contract);
    const auto *profile = model.graphical_profile();
    if (!profile) malformed("SSA invariants require a graphical model");
    if (contract.ir != model.name()) malformed("contract IR does not match project '" + model.name() + "'");
    for (const auto &name : profile->invariants) {
        if (!baseline(name) && !std::ranges::any_of(contract.invariants, [&](const auto &entry) {
                return entry.name == name;
            }))
            malformed("declared invariant '" + name + "' requires a matching --invariants contract entry");
    }
}

std::vector<InvariantResult> evaluate_invariants(const Model &model, const SsaProgram &program,
                                                const InvariantsContract &contract) {
    return evaluate_invariants(model, program, contract, {});
}

std::vector<InvariantResult> evaluate_invariants(const Model &model, const SsaProgram &program,
                                                const InvariantsContract &contract,
                                                const InvariantEvaluationOptions &options) {
    validate_invariants_contract(model, contract);
    const auto diagnostics = verify_ssa_program(model, program);
    if (!diagnostics.empty())
        malformed("SSA verification failed [" + diagnostics.front().code + "]: " + diagnostics.front().message);
    const Facts facts(program);
    detail::LuaInvariantBudget budget{std::min(options.lua_steps, std::size_t{4096})};
    std::vector<InvariantResult> results;
    for (const auto &entry : contract.invariants) {
        if (entry.kind == "lua_predicate") {
            if (!options.allow_lua)
                results.push_back({entry.name, entry.kind, InvariantStatus::unknown,
                                   "Lua predicates disabled; explicit allow_lua opt-in required (--allow-lua-invariants)"});
            else results.push_back(detail::evaluate_lua_invariant(program, entry, budget));
            continue;
        }
        if (!known(entry.kind)) {
            results.push_back({entry.name, entry.kind, InvariantStatus::unknown,
                               "unsupported invariant kind '" + entry.kind + "'"});
            continue;
        }
        const auto [satisfied, detail] = predicate(program, facts, entry);
        results.push_back({entry.name, entry.kind,
                           satisfied ? InvariantStatus::satisfied : InvariantStatus::violated, detail});
    }
    return results;
}

} // namespace dynamo
