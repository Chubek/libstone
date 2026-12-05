// Rewrite facet adapter: binds to Blackstone (blackstone.h C API + lrewrite).
//
// The facet's declared rules are matched to Blackstone's Lua kernels by name
// (with '-' normalised to '_'), and each matched kernel is run against the
// concrete program carried by the data-plane rewrite contract. The linear
// three-address program is lifted to a single-block SSA context, which is the
// representation the kernels consume; the result is lowered back to the
// three-address vocabulary before it is reported.
//
// The kernels directory comes from the contract's "kernels" field,
// DYNAMO_BLACKSTONE_KERNEL_DIR, or the compile definition of the same name. A
// relative path is resolved against the working directory, absolute facet
// source parent and optional project root, searching each one's ancestors.
// This keeps a checkout-relative value such as "blackstone/kernels" usable
// without embedding an absolute machine path.
//
// Truth contract (docs/02-semantic-facets.md, AGENTS.md §7):
//   - a rule with no matching kernel, or a kernel that reports no change,
//     leaves the input untouched: status "rejected", changed=false,
//     output_json "null";
//   - a kernel that reports a change returns status "applied" and the lowered
//     representation it actually produced;
//   - preconditions and the preservation contract are reported exactly as the
//     profile and the engine declare them; the adapter never claims a
//     preservation effect the kernel did not state.
#include "adapter.hpp"
#include "contract_json.hpp"

#include <blackstone.h>
extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <json/json.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dynamo::adapter {
namespace {

// ---------------------------------------------------------------------------
// Working representation: a straight-line program in Blackstone's SSA
// vocabulary. It is produced by lifting the contract's three-address program
// and is the shape the kernels mutate.
// ---------------------------------------------------------------------------

struct Operand {
    enum class Kind { Value, Integer } kind = Kind::Value;
    std::int64_t value = 0;   // SSA value id (Kind::Value)
    std::int64_t integer = 0; // literal (Kind::Integer)
    int bits = 64;            // width for integer literals
};

struct Instr {
    std::string op;             // "constant" | "add" | "mul" | "copy" | "return"
    bool has_result = false;
    std::int64_t result_id = 0;
    int bits = 64;              // width for value-producing integer ops
    std::vector<Operand> operands;
};

constexpr int kWidth = 64; // three-address immediates are declared sint<64>

// three-address op <-> Blackstone SSA op.
std::optional<std::string> lift_op(std::string_view op) {
    if (op == "const") return "constant";
    if (op == "add") return "add";
    if (op == "mul") return "mul";
    if (op == "copy") return "copy";
    if (op == "ret") return "return";
    return std::nullopt;
}

std::string lower_op(std::string_view op) {
    if (op == "constant") return "const";
    if (op == "copy") return "copy";
    if (op == "return") return "ret";
    return std::string(op); // add, mul, ... pass through
}

// ---------------------------------------------------------------------------
// Facet payload navigation: the declared rules, their preconditions, and the
// declared preservation list.
// ---------------------------------------------------------------------------

const ProfileField *field(const std::vector<ProfileField> &fields, std::string_view name) {
    for (const auto &f : fields)
        if (f.name && *f.name == name)
            return &f;
    return nullptr;
}

std::optional<std::string> as_string(const ProfileValue &value) {
    if (const auto *s = std::get_if<std::string>(&value))
        return *s;
    return std::nullopt;
}

const std::vector<ProfileField> *as_fields(const ProfileValue &value) {
    return std::get_if<std::vector<ProfileField>>(&value);
}

struct DeclaredRule {
    std::string name;
    std::string precondition;
};

struct DeclaredProfile {
    std::vector<DeclaredRule> rules;
    std::vector<std::string> preservation;
    std::string verify;
};

DeclaredProfile declared_profile(const FacetDescriptor &facet) {
    DeclaredProfile profile;
    if (const auto *rules = field(facet.payload, "rules")) {
        if (const auto *entries = as_fields(rules->value)) {
            for (const auto &entry : *entries) {
                DeclaredRule rule;
                if (const auto *table = as_fields(entry.value)) {
                    if (const auto *name = field(*table, "name"))
                        rule.name = as_string(name->value).value_or("");
                    if (const auto *pre = field(*table, "precondition"))
                        rule.precondition = as_string(pre->value).value_or("");
                } else if (const auto name = as_string(entry.value)) {
                    rule.name = *name; // a bare rule name with no table
                }
                if (!rule.name.empty())
                    profile.rules.push_back(std::move(rule));
            }
        }
    }
    if (const auto *preservation = field(facet.payload, "preservation")) {
        if (const auto *entries = as_fields(preservation->value))
            for (const auto &entry : *entries)
                if (auto s = as_string(entry.value))
                    profile.preservation.push_back(*s);
    }
    if (const auto *verify = field(facet.payload, "verify"))
        profile.verify = as_string(verify->value).value_or("");
    return profile;
}

// ---------------------------------------------------------------------------
// JSON serialisation helpers (jsoncpp).
// ---------------------------------------------------------------------------

std::string write_json(const Json::Value &value) {
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    return Json::writeString(writer, value);
}

Json::Value operand_json(const Operand &operand) {
    Json::Value out(Json::objectValue);
    if (operand.kind == Operand::Kind::Value)
        out["value"] = Json::Int64(operand.value);
    else
        out["imm"] = Json::Int64(operand.integer);
    return out;
}

Json::Value program_json(const std::vector<Instr> &program) {
    Json::Value out(Json::arrayValue);
    for (const auto &instr : program) {
        Json::Value item(Json::objectValue);
        item["op"] = lower_op(instr.op);
        if (instr.has_result)
            item["result"] = Json::Int64(instr.result_id);
        Json::Value operands(Json::arrayValue);
        for (const auto &operand : instr.operands)
            operands.append(operand_json(operand));
        item["operands"] = std::move(operands);
        out.append(std::move(item));
    }
    return out;
}

// ---------------------------------------------------------------------------
// Contract ingestion: the concrete program to rewrite.
// ---------------------------------------------------------------------------

struct Contract {
    std::vector<Instr> program;
    std::optional<std::string> kernels_path;
};

std::int64_t as_int(const Json::Value &value, std::string_view source, std::string_view where) {
    const auto integer = dynamo::detail::json_integer(value, source);
    if (!integer)
        throw std::runtime_error("rewrite contract: expected integer at " + std::string(where));
    return *integer;
}

Instr lift_instruction(const Json::Value &item, std::string_view source) {
    if (!item.isObject() || !item["op"].isString())
        throw std::runtime_error("rewrite contract: instruction requires an operation name");
    const std::string op = item["op"].asString();
    const auto ssa = lift_op(op);
    if (!ssa)
        throw std::runtime_error("rewrite contract: unknown operation '" + op + "'");

    Instr instr;
    instr.op = *ssa;
    if (item.isMember("result")) {
        instr.has_result = true;
        instr.result_id = as_int(item["result"], source, "instruction.result");
    }
    if (!item.isMember("operands") || !item["operands"].isArray())
        throw std::runtime_error("rewrite contract: instruction '" + op + "' requires an operands array");
    const auto &operands = item["operands"];
    const Json::ArrayIndex arity = (op == "add" || op == "mul") ? 2 : 1;
    if (operands.size() != arity)
        throw std::runtime_error("rewrite contract: instruction '" + op + "' has wrong operand count");
    for (const auto &operand : operands) {
        if (!operand.isObject())
            throw std::runtime_error("rewrite contract: operand must be an object");
        if (operand.isMember("value") && operand.isMember("imm"))
            throw std::runtime_error("rewrite contract: operand cannot contain both 'value' and 'imm'");
        Operand o;
        if (operand.isMember("value")) {
            o.kind = Operand::Kind::Value;
            o.value = as_int(operand["value"], source, "operand.value");
        } else if (operand.isMember("imm")) {
            o.kind = Operand::Kind::Integer;
            o.integer = as_int(operand["imm"], source, "operand.imm");
            o.bits = kWidth;
        } else {
            throw std::runtime_error("rewrite contract: operand requires 'value' or 'imm'");
        }
        instr.operands.push_back(o);
    }
    return instr;
}

Contract read_contract(const FacetRun &run) {
    Contract contract;
    if (run.contract_json.empty())
        throw std::runtime_error("rewrite facet requires a data-plane contract with a program");

    const auto root = read_contract_json(run.contract_json, "invalid rewrite contract JSON: ");
    const auto &program = root["program"];
    if (!program.isArray())
        throw std::runtime_error("rewrite contract requires a 'program' array");
    if (program.empty())
        throw std::runtime_error("rewrite contract: empty program");
    if (program.size() > dynamo::detail::input_limit::nodes)
        throw std::runtime_error("rewrite contract: too many instructions [too-large]");
    contract.program.reserve(program.size());
    for (const auto &item : program)
        contract.program.push_back(lift_instruction(item, run.contract_json));

    if (root.isMember("kernels")) {
        const auto &kernels = root["kernels"];
        if (!kernels.isString() || kernels.asString().find('\0') != std::string::npos)
            throw std::runtime_error("rewrite contract: 'kernels' must be a path string without NUL");
        contract.kernels_path = kernels.asString();
    }
    return contract;
}

// ---------------------------------------------------------------------------
// Lua context bridging. The push callback builds exactly one context table
// (the single-block SSA representation) and keeps a registry reference so the
// mutated table can be read back after the kernel returns.
// ---------------------------------------------------------------------------

struct Context {
    lua_State *L = nullptr;
    int ref = LUA_NOREF;
    std::vector<Instr> program;
};

void push_operand_table(lua_State *L, const Operand &operand) {
    lua_newtable(L);
    if (operand.kind == Operand::Kind::Value) {
        lua_pushstring(L, "value");
        lua_setfield(L, -2, "kind");
        lua_pushinteger(L, static_cast<lua_Integer>(operand.value));
        lua_setfield(L, -2, "value");
    } else {
        lua_pushstring(L, "integer");
        lua_setfield(L, -2, "kind");
        lua_pushinteger(L, static_cast<lua_Integer>(operand.integer));
        lua_setfield(L, -2, "integer");
        lua_pushinteger(L, operand.bits);
        lua_setfield(L, -2, "bits");
        lua_pushstring(L, "");
        lua_setfield(L, -2, "type_name");
    }
}

void push_instruction_table(lua_State *L, const Instr &instr) {
    lua_newtable(L);
    lua_pushlstring(L, instr.op.data(), instr.op.size());
    lua_setfield(L, -2, "op");
    if (instr.has_result) {
        lua_pushinteger(L, static_cast<lua_Integer>(instr.result_id));
        lua_setfield(L, -2, "result_id");
        lua_pushstring(L, "integer");
        lua_setfield(L, -2, "kind");
        lua_pushinteger(L, instr.bits);
        lua_setfield(L, -2, "bits");
        lua_pushstring(L, "");
        lua_setfield(L, -2, "type_name");
    }
    lua_newtable(L);
    for (std::size_t n = 0; n < instr.operands.size(); ++n) {
        push_operand_table(L, instr.operands[n]);
        lua_rawseti(L, -2, static_cast<lua_Integer>(n + 1));
    }
    lua_setfield(L, -2, "operands");
}

// value_types[result_id] = { kind="integer", bits=64, type_name="" }.
void push_value_types(lua_State *L, const std::vector<Instr> &program) {
    lua_newtable(L);
    for (const auto &instr : program) {
        if (!instr.has_result)
            continue;
        lua_newtable(L);
        lua_pushstring(L, "integer");
        lua_setfield(L, -2, "kind");
        lua_pushinteger(L, instr.bits);
        lua_setfield(L, -2, "bits");
        lua_pushstring(L, "");
        lua_setfield(L, -2, "type_name");
        lua_rawseti(L, -2, static_cast<lua_Integer>(instr.result_id));
    }
}

void push_context_table(lua_State *L, const std::vector<Instr> &program) {
    lua_newtable(L);
    const int context = lua_absindex(L, -1);

    lua_pushinteger(L, static_cast<lua_Integer>(program.size() + 1));
    lua_setfield(L, context, "next_value");
    lua_pushstring(L, "modular");
    lua_setfield(L, context, "integer_semantics");

    lua_newtable(L);
    lua_setfield(L, context, "new_types");

    push_value_types(L, program);
    lua_setfield(L, context, "value_types");

    // A straight-line program is a single basic block (id 1).
    lua_newtable(L);
    lua_newtable(L);
    for (std::size_t n = 0; n < program.size(); ++n) {
        push_instruction_table(L, program[n]);
        lua_rawseti(L, -2, static_cast<lua_Integer>(n + 1));
    }
    lua_rawseti(L, -2, 1);
    lua_setfield(L, context, "blocks");

    // Trivial dominator set: block 1 dominates itself.
    lua_newtable(L);
    lua_newtable(L);
    lua_pushboolean(L, true);
    lua_rawseti(L, -2, 1);
    lua_rawseti(L, -2, 1);
    lua_setfield(L, context, "dominators");

    lua_newtable(L);
    lua_setfield(L, context, "loop_list");
}

int push_context(lua_State *L, void *raw) {
    auto &context = *static_cast<Context *>(raw);
    try {
        context.L = L;
        push_context_table(L, context.program);
        lua_pushvalue(L, -1);
        context.ref = luaL_ref(L, LUA_REGISTRYINDEX);
        return 1;
    } catch (const std::exception &error) {
        lua_pushstring(L, error.what());
        return lua_error(L);
    }
}

// Read the mutated single-block context back into the program.
void read_context(Context &context) {
    lua_State *L = context.L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, context.ref);
    const int table = lua_absindex(L, -1);

    lua_getfield(L, table, "blocks");
    if (!lua_istable(L, -1))
        throw std::runtime_error("blackstone context lost its blocks table");
    lua_rawgeti(L, -1, 1);
    if (!lua_istable(L, -1))
        throw std::runtime_error("blackstone context lost block 1");
    const int block = lua_absindex(L, -1);

    const lua_Integer count = static_cast<lua_Integer>(lua_rawlen(L, block));
    std::vector<Instr> program;
    program.reserve(static_cast<std::size_t>(count));
    for (lua_Integer n = 1; n <= count; ++n) {
        lua_rawgeti(L, block, n);
        const int inst = lua_absindex(L, -1);
        Instr instr;

        lua_getfield(L, inst, "op");
        instr.op = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);

        lua_getfield(L, inst, "result_id");
        if (lua_isinteger(L, -1)) {
            instr.has_result = true;
            instr.result_id = static_cast<std::int64_t>(lua_tointeger(L, -1));
        }
        lua_pop(L, 1);

        lua_getfield(L, inst, "bits");
        if (lua_isinteger(L, -1))
            instr.bits = static_cast<int>(lua_tointeger(L, -1));
        lua_pop(L, 1);

        lua_getfield(L, inst, "operands");
        if (lua_istable(L, -1)) {
            const int operands = lua_absindex(L, -1);
            const lua_Integer operand_count = static_cast<lua_Integer>(lua_rawlen(L, operands));
            for (lua_Integer m = 1; m <= operand_count; ++m) {
                lua_rawgeti(L, operands, m);
                Operand operand;
                lua_getfield(L, -1, "kind");
                const std::string kind = lua_tostring(L, -1) ? lua_tostring(L, -1) : "";
                lua_pop(L, 1);
                if (kind == "value") {
                    operand.kind = Operand::Kind::Value;
                    lua_getfield(L, -1, "value");
                    operand.value = static_cast<std::int64_t>(lua_tointeger(L, -1));
                    lua_pop(L, 1);
                } else {
                    operand.kind = Operand::Kind::Integer;
                    lua_getfield(L, -1, "integer");
                    operand.integer = static_cast<std::int64_t>(lua_tointeger(L, -1));
                    lua_pop(L, 1);
                    lua_getfield(L, -1, "bits");
                    if (lua_isinteger(L, -1))
                        operand.bits = static_cast<int>(lua_tointeger(L, -1));
                    lua_pop(L, 1);
                }
                lua_pop(L, 1);
                instr.operands.push_back(operand);
            }
        }
        lua_pop(L, 1);
        lua_pop(L, 1);

        program.push_back(std::move(instr));
    }
    lua_pop(L, 3); // block, blocks, context table
    luaL_unref(L, LUA_REGISTRYINDEX, context.ref);
    context.ref = LUA_NOREF;
    context.program = std::move(program);
}

// ---------------------------------------------------------------------------
// Kernel catalog: enumerate and resolve by name (exact, then '-'->'_').
// ---------------------------------------------------------------------------

struct Kernel {
    std::string name;
    std::string ir;
    std::string phase;
    std::string documentation;
    std::vector<std::string> requirements;
    std::vector<std::string> preserves;
};

std::string normalized(std::string name) {
    std::replace(name.begin(), name.end(), '-', '_');
    return name;
}

struct Catalog {
    blackstone_runtime *runtime = nullptr;
    std::vector<Kernel> kernels;
    std::map<std::string, std::size_t> by_name;

    Catalog() : runtime(blackstone_create()) {
        if (!runtime)
            throw std::runtime_error("could not create the Blackstone runtime");
    }
    ~Catalog() {
        if (runtime)
            blackstone_destroy(runtime);
    }
    Catalog(const Catalog &) = delete;
    Catalog &operator=(const Catalog &) = delete;

    void load_directory(const std::string &path) {
        if (blackstone_load_directory(runtime, path.c_str()) != 0)
            throw std::runtime_error(std::string("blackstone: ") + blackstone_last_error(runtime));
        const std::size_t count = blackstone_kernel_count(runtime);
        kernels.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            blackstone_kernel_info info{};
            if (blackstone_kernel_get(runtime, i, &info) != 0)
                throw std::runtime_error("blackstone: failed to read kernel metadata");
            Kernel kernel;
            kernel.name = info.name;
            kernel.ir = info.ir;
            kernel.phase = info.phase;
            kernel.documentation = info.documentation ? info.documentation : "";
            const std::size_t requirements = blackstone_requirement_count(runtime, i);
            for (std::size_t r = 0; r < requirements; ++r)
                kernel.requirements.push_back(blackstone_requirement_get(runtime, i, r));
            const std::size_t preserves = blackstone_preservation_count(runtime, i);
            for (std::size_t p = 0; p < preserves; ++p)
                kernel.preserves.push_back(blackstone_preservation_get(runtime, i, p));
            by_name[kernel.name] = kernels.size();
            kernels.push_back(std::move(kernel));
        }
    }

    const Kernel *find(std::string_view rule_name) const {
        if (const auto it = by_name.find(std::string(rule_name)); it != by_name.end())
            return &kernels[it->second];
        if (const auto it = by_name.find(normalized(std::string(rule_name))); it != by_name.end())
            return &kernels[it->second];
        return nullptr;
    }
};

const char *kDefaultKernelDir =
#ifdef DYNAMO_BLACKSTONE_KERNEL_DIR
    DYNAMO_BLACKSTONE_KERNEL_DIR;
#else
    nullptr;
#endif

namespace fs = std::filesystem;

bool is_directory_path(const fs::path &path) {
    std::error_code error;
    return fs::is_directory(path, error);
}

std::vector<fs::path> resolution_roots(const FacetRun &run) {
    std::vector<fs::path> roots;
    auto append_ancestors = [&](fs::path directory) {
        while (directory.is_absolute()) {
            if (std::find(roots.begin(), roots.end(), directory) == roots.end())
                roots.push_back(directory);
            const fs::path parent = directory.parent_path();
            if (parent == directory)
                break;
            directory = parent;
        }
    };

    // Keep existing CWD and absolute-source precedence for library callers.
    std::error_code error;
    const fs::path cwd = fs::current_path(error);
    if (!error)
        append_ancestors(cwd);
    append_ancestors(fs::path(run.facet.source_path).parent_path());
    // The CLI preserves project-relative descriptor paths; it sends the
    // project root separately so the same ancestor search still reaches it.
    append_ancestors(run.project_root);
    return roots;
}

std::optional<std::string> requested_kernels_directory(const Contract &contract) {
    if (contract.kernels_path && !contract.kernels_path->empty())
        return *contract.kernels_path;
    if (const char *env = std::getenv("DYNAMO_BLACKSTONE_KERNEL_DIR"); env && *env)
        return std::string(env);
    if (kDefaultKernelDir && *kDefaultKernelDir)
        return std::string(kDefaultKernelDir);
    return std::nullopt;
}

// Resolve the kernels directory from (in order) the contract 'kernels' field,
// DYNAMO_BLACKSTONE_KERNEL_DIR, or the DYNAMO_BLACKSTONE_KERNEL_DIR compile
// definition. Only the selected path is resolved: an unusable explicit path
// does not fall back to another setting. Absolute paths are used as given.
std::string kernels_directory(const Contract &contract, const FacetRun &run) {
    const auto requested = requested_kernels_directory(contract);
    if (!requested)
        throw std::runtime_error("blackstone kernels directory is unavailable: set the "
                                 "contract 'kernels' field, DYNAMO_BLACKSTONE_KERNEL_DIR, "
                                 "or compile with DYNAMO_BLACKSTONE_KERNEL_DIR");

    const fs::path path(*requested);
    if (path.is_absolute()) {
        if (is_directory_path(path))
            return path.lexically_normal().string();
        throw std::runtime_error("blackstone kernels directory '" + path.string() +
                                 "' does not exist");
    }

    std::string tried;
    for (const auto &root : resolution_roots(run)) {
        const fs::path candidate = root / path;
        if (is_directory_path(candidate))
            return candidate.lexically_normal().string();
        if (!tried.empty())
            tried += ", ";
        tried += candidate.string();
    }
    throw std::runtime_error("blackstone kernels directory '" + path.string() +
                             "' was not found; looked in: " +
                             (tried.empty() ? std::string("<no working directory>") : tried));
}

// The analyses a single-block SSA host provides to every kernel.
const char *const kAnalyses[] = {"loop_info", "def_use", "dominators", "cfg"};

} // namespace

RewriteResult run_rewrite(const FacetRun &run)
{
    const DeclaredProfile profile = declared_profile(run.facet);
    if (profile.rules.empty())
        throw std::runtime_error("rewrite facet declares no rules");

    const Contract contract = read_contract(run);
    const std::string kernels_dir = kernels_directory(contract, run);

    Catalog catalog;
    catalog.load_directory(kernels_dir);
    if (catalog.kernels.empty())
        throw std::runtime_error("blackstone kernel directory '" + kernels_dir + "' is empty");

    std::vector<Instr> program = contract.program;
    bool changed = false;
    std::vector<std::string> applied;

    Json::Value preconditions(Json::arrayValue);
    Json::Value engine_preservation(Json::objectValue);

    for (const auto &rule : profile.rules) {
        const Kernel *kernel = catalog.find(rule.name);

        Json::Value precondition(Json::objectValue);
        precondition["name"] = rule.name;
        precondition["precondition"] = rule.precondition;
        if (kernel) {
            Json::Value requires_(Json::arrayValue);
            for (const auto &requirement : kernel->requirements)
                requires_.append(requirement);
            precondition["engine_requires"] = std::move(requires_);

            Json::Value preserves(Json::arrayValue);
            for (const auto &preservation : kernel->preserves)
                preserves.append(preservation);
            engine_preservation[kernel->name] = std::move(preserves);
        } else {
            precondition["engine_requires"] = Json::Value(Json::arrayValue);
        }
        preconditions.append(std::move(precondition));

        if (!kernel)
            continue; // no kernel: unmatched, leave the program untouched

        Context context{};
        context.program = program;
        int kernel_changed = 0;
        const int status = blackstone_run(catalog.runtime, kernel->name.c_str(), "ssa",
                                          kAnalyses, std::size(kAnalyses), push_context,
                                          &context, &kernel_changed);
        if (status != 0)
            throw std::runtime_error(std::string("blackstone: ") + blackstone_last_error(catalog.runtime));
        if (kernel_changed) {
            read_context(context);
            program = std::move(context.program);
            changed = true;
            applied.push_back(kernel->name);
        } else if (context.ref != LUA_NOREF) {
            luaL_unref(context.L, LUA_REGISTRYINDEX, context.ref);
            context.ref = LUA_NOREF;
        }
    }

    Json::Value preservation(Json::objectValue);
    Json::Value declared(Json::arrayValue);
    for (const auto &item : profile.preservation)
        declared.append(item);
    preservation["profile"] = std::move(declared);
    preservation["engine"] = std::move(engine_preservation);

    RewriteResult result;
    result.preconditions_json = write_json(preconditions);
    result.preservation_json = write_json(preservation);

    std::string engine = "blackstone " + std::string(blackstone_version());
    if (changed) {
        result.status = "applied";
        result.changed = true;
        result.output_json = write_json(program_json(program));
        engine += " kernels=[";
        for (std::size_t i = 0; i < applied.size(); ++i) {
            if (i)
                engine += ",";
            engine += applied[i];
        }
        engine += "]";
    } else {
        result.status = "rejected";
        result.changed = false;
        result.output_json = "null";
        engine += " (no matched kernel changed the program)";
    }
    result.engine = std::move(engine);
    return result;
}

} // namespace dynamo::adapter
