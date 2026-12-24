/** @file JiteratiBinding.cpp
 *  @brief Lua macro invocation, IR emission and graph snapshots.
 */
#include "Jiterati-Macro.hpp"
#include "Jiterati-VM.hpp"

#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace jiterati {
namespace {

char const* host_arch() {
#if defined(__x86_64__) || defined(_M_X64)
    return "amd64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "aarch64";
#elif defined(__riscv) && __riscv_xlen == 64
    return "rv64";
#elif defined(__wasm__)
    return "wasm";
#else
    return "unknown";
#endif
}

char const* host_os() {
#if defined(_WIN32)
    return "windows";
#elif defined(__APPLE__)
    return "darwin";
#elif defined(__linux__)
    return "linux";
#elif defined(__wasm__)
    return "wasm";
#else
    return "unknown";
#endif
}

void bind_macros(sol::state_view lua, sol::table lj, std::shared_ptr<MacroRegistry> registry) {
    auto macro = lua.create_table();
    macro.set_function("count", [registry] { return registry->size(); });
    macro.set_function("exists", [registry](std::string const& name) { return registry->has(name); });
    macro.set_function("new", [registry](std::string const& name) { registry->emplace(name); });

    // Keep callback tables and self-references in Lua so the collector can
    // reclaim replaced macros, including those whose callbacks close over M.
    sol::function install = lua.script(R"lua(
        return function(api)
            local register, exists = api.new, api.exists
            local definitions = {}

            local function invoke(macro, hook, ...)
                local callback = macro[hook]
                if callback == nil then return end
                if type(callback) ~= "function" then
                    error("ljiterati.macro callback is not callable: " .. hook, 0)
                end
                return callback(...)
            end

            local function complete(macro, ok, ...)
                local cleaned, cleanup_error = pcall(invoke, macro, "cleanup")
                if not ok then error((...), 0) end
                if not cleaned then error(cleanup_error, 0) end
                return ...
            end

            function api.get(name)
                if exists(name) then return definitions[name] end
            end

            function api.run(macro, ...)
                if type(macro) == "string" then
                    local name = macro
                    macro = api.get(name)
                    if not macro then error("unknown Jiterati macro: " .. name, 2) end
                end
                if type(macro) ~= "table" then error("expected a Jiterati macro table", 2) end
                invoke(macro, "init")
                return complete(macro, pcall(invoke, macro, "main", ...))
            end

            function api.new(name)
                if type(name) ~= "string" then error("expected a Jiterati macro name", 2) end
                register(name)
                local macro = { name = name }
                macro.run = function(...)
                    if rawequal((...), macro) then return api.run(...) end
                    return api.run(macro, ...)
                end
                definitions[name] = macro
                return macro
            end
        end
    )lua");
    install(macro);
    lj["macro"] = macro;
}

std::pair<char const*, Type> const primitive_types[] = {
    {"void", Type(PrimType::Void)}, {"i1", Type(PrimType::I1)},
    {"i8", Type(PrimType::I8)}, {"i16", Type(PrimType::I16)}, {"i32", Type(PrimType::I32)},
    {"i64", Type(PrimType::I64)}, {"f32", Type(PrimType::F32)}, {"f64", Type(PrimType::F64)},
    {"ptr", Type(PrimType::Ptr)},
};

Type read_type(std::string const& name) {
    for (auto const& [text, type] : primitive_types) {
        if (name == text) return type;
    }
    throw std::invalid_argument("unknown Jiterati type: " + name);
}

Function const& checked_function(sol::object const& object) {
    auto* fn = object.is<Function const*>() ? object.as<Function const*>() : nullptr;
    if (!fn) throw std::invalid_argument("expected a Jiterati function");
    return *fn;
}

std::string checked_label(sol::object const& object) {
    if (object.get_type() != sol::type::string) throw std::invalid_argument("expected a macro label");
    return object.as<std::string>();
}

struct MacroValue {
    std::weak_ptr<Function> owner;
    Value value;
    Type local_type; // Non-void for a mutable slot; load dereferences it.
};

class Emitter {
public:
    Emitter(std::string name, Type result, std::vector<Type> params) {
        auto module = std::make_shared<Module>(name);
        auto* fn = module->create_function(std::move(name), result, std::move(params));
        function = std::shared_ptr<Function>(module, fn);
        block = fn->create_block("entry");
    }

    std::shared_ptr<Function> function;

    void finish() const {
        for (auto const& [name, label] : labels) {
            if (!label.defined) throw std::invalid_argument("undefined macro label: " + name);
        }
        if (block) throw std::invalid_argument("unterminated macro block: " + block->name());
    }

    void load(sol::object const& object) {
        open_block();
        if (object.is<MacroValue>()) {
            auto value = checked_value(object);
            stack.push_back(value.local_type.is_void()
                ? value.value : block->load(value.local_type, value.value));
        } else {
            stack.push_back(literal(object));
        }
    }

    void const_i32(int64_t value) {
        open_block();
        if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max()) {
            throw std::invalid_argument("macro i32 constant out of range");
        }
        stack.push_back(function->const_i32(static_cast<int32_t>(value)));
    }

    void constant(sol::object const& object) {
        open_block();
        stack.push_back(literal(object));
    }

    void binary(Opcode op) {
        open_block();
        if (stack.size() < 2) throw std::invalid_argument("macro operand stack underflow");
        auto rhs = stack.back();
        auto lhs = stack[stack.size() - 2];
        auto type = function->value_type(lhs);
        if (type != function->value_type(rhs) || !type.is_int()) {
            throw std::invalid_argument("macro arithmetic requires matching integer operands");
        }
        stack.pop_back();
        stack.back() = block->build_instruction(op, op == Opcode::ICmpEq ? Type::i1() : type, {lhs, rhs});
    }

    MacroValue local(sol::object const& initial) {
        if (block != function->entry_block()) {
            throw std::invalid_argument("macro locals must be initialized in the entry block");
        }
        load(initial);
        auto value = stack.back();
        stack.pop_back();
        auto type = function->value_type(value);
        auto size = function->make_constant(static_cast<int32_t>(type.size()), Type::i32())->operand(0);
        auto address = block->build_instruction(Opcode::Alloca, Type::ptr(), {size});
        block->store(address, value);
        return {function, address, type};
    }

    void store(sol::object const& object) {
        open_block();
        auto slot = checked_local(object);
        if (stack.empty() || function->value_type(stack.back()) != slot.local_type) {
            throw std::invalid_argument("macro store requires a value matching the local type");
        }
        block->store(slot.value, stack.back());
        stack.pop_back();
    }

    void decrement(sol::object const& object) {
        open_block();
        auto slot = checked_local(object);
        if (!slot.local_type.is_int()) throw std::invalid_argument("macro decrement requires an integer local");
        auto value = block->load(slot.local_type, slot.value);
        auto one = function->make_constant(int64_t(1), slot.local_type)->operand(0);
        block->store(slot.value, block->sub(value, one));
    }

    void start_label(std::string const& name) {
        require_empty_stack();
        auto& next = label_for(name);
        if (next.defined) throw std::invalid_argument("duplicate macro label: " + name);
        if (block) branch(next.block);
        next.defined = true;
        block = next.block;
    }

    void jump(std::string const& name) {
        open_block();
        require_empty_stack();
        branch(label_for(name).block);
    }

    void jump_if(std::string const& name, sol::optional<std::string> const& otherwise) {
        open_block();
        if (stack.size() != 1 || function->value_type(stack.back()) != Type::i1()) {
            throw std::invalid_argument("macro jump_if requires exactly one i1 condition");
        }
        auto* target = label_for(name).block;
        auto* alternate = otherwise
            ? label_for(*otherwise).block
            : function->create_block(".fallthrough." + std::to_string(++fallthroughs));
        block->cond_br(stack.back(), target, alternate);
        block = otherwise ? nullptr : alternate;
        stack.clear();
    }

    void ret(bool with_value) {
        open_block();
        if (with_value && !function->ret_type().is_void()) {
            if (stack.size() != 1 || function->value_type(stack.back()) != function->ret_type()) {
                throw std::invalid_argument("macro ret requires exactly one value of the return type");
            }
            block->ret(stack.back());
            stack.clear();
        } else {
            require_empty_stack();
            if (!function->ret_type().is_void()) throw std::invalid_argument("macro ret_void requires a void function");
            block->ret_void();
        }
        block = nullptr;
    }

private:
    struct Label {
        Block* block = nullptr;
        bool defined = false;
    };

    Block* block = nullptr;
    std::vector<Value> stack;
    std::unordered_map<std::string, Label> labels;
    std::size_t fallthroughs = 0;

    void open_block() const {
        if (!block) throw std::invalid_argument("macro instruction after terminator requires a label");
    }

    void require_empty_stack() const {
        if (!stack.empty()) throw std::invalid_argument("macro operand stack must be empty at block boundaries");
    }

    Label& label_for(std::string const& name) {
        if (name.empty() || name == "entry" || name.rfind(".fallthrough.", 0) == 0) {
            throw std::invalid_argument("invalid macro label: " + name);
        }
        auto& label = labels[name];
        if (!label.block) label.block = function->create_block(name);
        return label;
    }

    void branch(Block* target) {
        block->make_instruction(Opcode::Br, Type::void_ty(), {});
        block->set_successors({target});
        block = nullptr;
    }

    MacroValue checked_value(sol::object const& object) const {
        if (!object.is<MacroValue>()) throw std::invalid_argument("expected a macro IR value");
        auto value = object.as<MacroValue>();
        if (value.owner.lock() != function) throw std::invalid_argument("macro value belongs to another function build");
        return value;
    }

    MacroValue checked_local(sol::object const& object) const {
        auto value = checked_value(object);
        if (value.local_type.is_void()) throw std::invalid_argument("expected a mutable macro local");
        return value;
    }

    Value literal(sol::object const& object) const {
        if (object.get_type() == sol::type::boolean) return function->const_bool(object.as<bool>());
        if (object.get_type() == sol::type::number) {
            object.push();
            auto* lua = object.lua_state();
            bool const integer = lua_isinteger(lua, -1) != 0;
            lua_pop(lua, 1);
            if (!integer) return function->make_constant(object.as<double>(), Type::f64())->operand(0);
            auto value = object.as<int64_t>();
            if (value >= std::numeric_limits<int32_t>::min() && value <= std::numeric_limits<int32_t>::max()) {
                return function->const_i32(static_cast<int32_t>(value));
            }
            return function->const_i64(value);
        }
        throw std::invalid_argument("macro load requires a Lua number, boolean, or IR value");
    }
};

void bind_emitter(sol::state_view lua, sol::table lj) {
    struct BuildScope {
        Emitter*& active;
        Emitter* previous;
        BuildScope(Emitter*& context, Emitter& emitter)
            : active(context), previous(std::exchange(context, &emitter)) {}
        ~BuildScope() { active = previous; }
    };
    auto active = std::make_shared<Emitter*>(nullptr);
    auto ir = lua.create_table();
    ir.set_function("build", [active](std::string name, std::string const& result,
                                     sol::object const& parameter_types, sol::object const& callback) {
        if (parameter_types.get_type() != sol::type::table || callback.get_type() != sol::type::function) {
            throw std::invalid_argument("ir.build requires a parameter-type array and an emitter callback");
        }
        auto types = parameter_types.as<sol::table>();
        auto emit = callback.as<sol::protected_function>();
        auto count = types.size();
        std::size_t entries = 0;
        types.for_each([&](sol::object const&, sol::object const&) { ++entries; });
        if (entries != count) throw std::invalid_argument("expected a dense macro parameter-type array");
        std::vector<Type> params;
        for (std::size_t i = 1; i <= count; ++i) {
            auto type = types.raw_get<sol::object>(i);
            if (type.get_type() != sol::type::string) throw std::invalid_argument("expected a macro parameter type");
            params.push_back(read_type(type.as<std::string>()));
            if (params.back().is_void()) throw std::invalid_argument("macro parameters cannot be void");
        }
        Emitter emitter(std::move(name), read_type(result), std::move(params));
        BuildScope scope(*active, emitter);
        std::vector<MacroValue> args;
        for (std::size_t i = 0; i < emitter.function->param_count(); ++i) {
            args.push_back({emitter.function, emitter.function->param_value(i), Type::void_ty()});
        }
        auto run = emit(sol::as_args(args));
        if (!run.valid()) {
            sol::error error = run;
            throw std::runtime_error(error.what());
        }
        emitter.finish();
        return emitter.function;
    });
    ir.set_function("print", [](sol::object const& value) { return checked_function(value).to_string(); });
    lj["ir"] = ir;

    auto insn = lua.create_table();
    insn.set_function("nop", [] { return "nop"; });
    insn.set_function("load", [active](sol::object const& value) {
        if (*active) (*active)->load(value);
        return "load";
    });
    insn.set_function("const", [active](sol::object const& value) {
        if (*active) (*active)->constant(value);
        return "const";
    });
    insn.set_function("const_i32", [active](int64_t value) {
        if (*active) (*active)->const_i32(value);
        return "const_i32";
    });
    for (auto const& [name, opcode] : std::initializer_list<std::pair<char const*, Opcode>>{
             {"add", Opcode::Add}, {"sub", Opcode::Sub}, {"mul", Opcode::Mul},
             {"div", Opcode::SDiv}, {"mod", Opcode::SRem}, {"cmp_eq", Opcode::ICmpEq}}) {
        insn.set_function(name, [active, name = name, opcode = opcode] {
            if (*active) (*active)->binary(opcode);
            return name;
        });
    }
    insn.set_function("local_value", [active](sol::object value, sol::this_state state) {
        return *active ? sol::make_object(state, (*active)->local(value)) : value;
    });
    insn.set_function("store", [active](sol::object const& slot) {
        if (*active) (*active)->store(slot);
        return "store";
    });
    insn.set_function("dec", [active](sol::object const& slot) {
        if (*active) (*active)->decrement(slot);
        return "dec";
    });
    insn.set_function("label", [active](sol::object const& name) {
        if (*active) (*active)->start_label(checked_label(name));
        return "label";
    });
    insn.set_function("jump", [active](sol::object const& name) {
        if (*active) (*active)->jump(checked_label(name));
        return "jump";
    });
    insn.set_function("jump_if", [active](sol::object const& name, sol::optional<std::string> otherwise) {
        if (*active) (*active)->jump_if(checked_label(name), otherwise);
        return "jump_if";
    });
    insn.set_function("ret", [active] {
        if (*active) (*active)->ret(true);
        return "ret";
    });
    insn.set_function("ret_void", [active] {
        if (*active) (*active)->ret(false);
        return "ret_void";
    });
    lj["insn"] = insn;
    auto label = lua.create_table();
    label.set_function("new", [](std::string name) { return name; });
    lj["label"] = label;
}

enum class GraphKind { CFG, DFG, PDG };

struct Graph {
    Graph(sol::state_view lua, char const* kind, Function const& fn)
        : state(lua), graph(lua.create_table()), nodes(lua.create_table()), edges(lua.create_table()) {
        graph["kind"] = kind;
        graph["name"] = fn.name();
        graph["nodes"] = nodes;
        graph["edges"] = edges;
    }

    sol::table node(char const* kind) {
        auto value = state.create_table();
        value["kind"] = kind;
        value["id"] = ++node_count;
        nodes[node_count] = value;
        return value;
    }

    sol::table edge(std::size_t from, std::size_t to, char const* kind) {
        auto value = state.create_table();
        value["from"] = from;
        value["to"] = to;
        value["kind"] = kind;
        edges[++edge_count] = value;
        return value;
    }

    sol::state_view state;
    sol::table graph, nodes, edges;
    std::size_t node_count = 0, edge_count = 0;
};

struct Flow {
    explicit Flow(Function const& fn) : successors(fn.blocks().size()), predecessors(fn.blocks().size()) {
        for (auto const& block : fn.blocks()) indices.emplace(block.get(), indices.size());
        for (auto const& block : fn.blocks()) {
            auto from = indices.at(block.get());
            for (auto* successor : block->successors()) {
                auto to = indices.at(successor);
                successors[from].push_back(to);
                predecessors[to].push_back(from);
            }
        }
    }

    std::unordered_map<Block const*, std::size_t> indices;
    std::vector<std::vector<std::size_t>> successors, predecessors;
};

// Classical exit-based postdominance. A virtual exit joins real exits and
// gives blocks from which no real exit is reachable an exit of their own.
std::vector<std::vector<bool>> postdominators(Flow const& cfg) {
    auto size = cfg.successors.size();
    std::vector<std::size_t> work;
    std::vector<bool> can_exit(size);
    for (std::size_t block = 0; block < size; ++block) {
        if (cfg.successors[block].empty()) {
            can_exit[block] = true;
            work.push_back(block);
        }
    }
    for (std::size_t i = 0; i < work.size(); ++i) {
        for (auto predecessor : cfg.predecessors[work[i]]) {
            if (!can_exit[predecessor]) {
                can_exit[predecessor] = true;
                work.push_back(predecessor);
            }
        }
    }

    std::vector<std::vector<bool>> result(size, std::vector<bool>(size, true));
    bool changed;
    do {
        changed = false;
        for (std::size_t block = size; block-- > 0;) {
            auto const& successors = cfg.successors[block];
            std::vector<bool> next(size, can_exit[block] && !successors.empty());
            if (can_exit[block]) {
                for (auto successor : successors) {
                    for (std::size_t candidate = 0; candidate < size; ++candidate) {
                        next[candidate] = next[candidate] && result[successor][candidate];
                    }
                }
            }
            next[block] = true;
            if (next != result[block]) {
                changed = true;
                result[block] = std::move(next);
            }
        }
    } while (changed);
    return result;
}

using InstructionNodes = std::unordered_map<Instruction const*, std::size_t>;

void add_control_dependences(Graph& graph, Function const& fn, Flow const& cfg, InstructionNodes const& ids) {
    auto const postdom = postdominators(cfg);
    for (std::size_t block = 0; block < fn.blocks().size(); ++block) {
        auto const& successors = cfg.successors[block];
        auto const& instructions = fn.blocks()[block]->instructions();
        if (successors.size() < 2 || instructions.empty() ||
            std::all_of(successors.begin(), successors.end(),
                        [&](std::size_t target) { return target == successors.front(); })) continue;

        auto* branch = instructions.back();
        for (std::size_t i = 0; i < successors.size(); ++i) {
            for (std::size_t dependent = 0; dependent < fn.blocks().size(); ++dependent) {
                if (!postdom[successors[i]][dependent]) continue;
                if (block != dependent && postdom[block][dependent]) continue;
                for (auto* instruction : fn.blocks()[dependent]->instructions()) {
                    graph.edge(ids.at(branch), ids.at(instruction), "control")["successor"] = i + 1;
                }
            }
        }
    }
}

void add_memory_dependences(Graph& graph, Function const& fn, Flow const& cfg, InstructionNodes const& ids) {
    struct Access {
        std::size_t node, block, position;
        Value address;
        bool reads, writes;
    };
    std::vector<Access> accesses;
    std::unordered_set<int32_t> allocations;
    for (auto const& block : fn.blocks()) {
        auto block_id = cfg.indices.at(block.get());
        auto const& instructions = block->instructions();
        for (std::size_t i = 0; i < instructions.size(); ++i) {
            auto* inst = instructions[i];
            switch (inst->opcode()) {
                case Opcode::Alloca:
                    allocations.insert(Value::vreg(inst->id()).raw());
                    break;
                case Opcode::Load:
                    accesses.push_back({ids.at(inst), block_id, i, inst->operand(0), true, false});
                    break;
                case Opcode::Store:
                    accesses.push_back({ids.at(inst), block_id, i, inst->operand(0), false, true});
                    break;
                case Opcode::Call:
                    accesses.push_back({ids.at(inst), block_id, i, Value::none(), true, true});
                    break;
                default: break;
            }
        }
    }

    // Conservative ordering edges along nonempty CFG paths, including
    // loop-carried edges. Distinct direct allocations cannot alias.
    std::size_t computed_block = fn.blocks().size();
    std::vector<bool> reachable;
    for (auto const& from : accesses) {
        if (from.block != computed_block) {
            computed_block = from.block;
            reachable.assign(fn.blocks().size(), false);
            auto work = cfg.successors[from.block];
            for (std::size_t i = 0; i < work.size(); ++i) {
                auto block = work[i];
                if (reachable[block]) continue;
                reachable[block] = true;
                auto const& successors = cfg.successors[block];
                work.insert(work.end(), successors.begin(), successors.end());
            }
        }
        for (auto const& to : accesses) {
            if (!from.writes && !to.writes) continue;
            if (!reachable[to.block] && !(from.block == to.block && from.position < to.position)) continue;
            if (from.address != to.address &&
                allocations.count(from.address.raw()) && allocations.count(to.address.raw())) continue;
            auto edge = graph.edge(from.node, to.node, "memory");
            edge["flow"] = from.writes && to.reads;
            edge["anti"] = from.reads && to.writes;
            edge["output"] = from.writes && to.writes;
        }
    }
}

sol::table function_graph(sol::state_view lua, Function const& fn, GraphKind kind) {
    Graph graph(lua, kind == GraphKind::CFG ? "cfg" : kind == GraphKind::DFG ? "dfg" : "pdg", fn);
    Flow cfg(fn);
    if (kind == GraphKind::CFG) {
        if (!fn.blocks().empty()) graph.graph["entry"] = 1;
        for (auto const& block : fn.blocks()) {
            graph.node("block")["name"] = block->name();
            auto from = cfg.indices.at(block.get());
            for (std::size_t i = 0; i < cfg.successors[from].size(); ++i) {
                graph.edge(from + 1, cfg.successors[from][i] + 1, "flow")["successor"] = i + 1;
            }
        }
        return graph.graph;
    }

    std::unordered_map<int32_t, std::size_t> definitions;
    for (std::size_t i = 0; i < fn.param_count(); ++i) {
        auto node = graph.node("parameter");
        node["index"] = i + 1;
        node["type"] = fn.param_types()[i].to_string();
        definitions.emplace(fn.param_value(i).raw(), graph.node_count);
    }
    for (std::size_t i = 0; i < fn.const_count(); ++i) {
        auto node = graph.node("constant");
        auto index = static_cast<uint32_t>(i);
        auto type = fn.const_type(index);
        node["index"] = i + 1;
        node["type"] = type.to_string();
        node["value"] = constant_to_string(fn.const_value(index), type);
        definitions.emplace(Value::const_idx(index).raw(), graph.node_count);
    }

    InstructionNodes ids;
    for (auto const& block : fn.blocks()) {
        std::size_t position = 0;
        for (auto* inst : block->instructions()) {
            auto node = graph.node("instruction");
            node["instruction"] = inst->id();
            node["opcode"] = opcode_name(inst->opcode());
            node["type"] = inst->type().to_string();
            node["block"] = cfg.indices.at(block.get()) + 1;
            node["block_name"] = block->name();
            node["position"] = ++position;
            if (!inst->name().empty()) node["name"] = inst->name();
            ids.emplace(inst, graph.node_count);
            if (!inst->type().is_void()) {
                definitions.emplace(Value::vreg(inst->id()).raw(), graph.node_count);
            }
        }
    }
    for (auto const& inst : fn.instr_storage()) {
        // Function::const_i32 et al. return detached Copy results. Normalize
        // those aliases to the same constant node as direct pool operands.
        if (ids.count(&inst) || inst.opcode() != Opcode::Copy ||
            inst.operands().size() != 1 || !inst.operand(0).is_const()) continue;
        auto constant = definitions.find(inst.operand(0).raw());
        if (constant != definitions.end()) definitions.emplace(Value::vreg(inst.id()).raw(), constant->second);
    }
    for (auto const& block : fn.blocks()) {
        for (auto* inst : block->instructions()) {
            auto op = inst->opcode();
            // These operands encode destinations, allocation sizes or
            // parameter indices, rather than ordinary SSA uses.
            if (op == Opcode::Br || op == Opcode::Alloca || op == Opcode::GetParam) continue;
            std::size_t start = op == Opcode::Call || op == Opcode::Phi ? 1 : 0;
            std::size_t stride = op == Opcode::Phi ? 2 : 1;
            for (std::size_t i = start; i < inst->operands().size(); i += stride) {
                auto from = definitions.find(inst->operand(i).raw());
                if (from == definitions.end()) continue;
                auto edge = graph.edge(from->second, ids.at(inst), "data");
                edge["operand"] = i + 1;
                if (op == Opcode::Phi && i / 2 < inst->incoming_blocks().size()) {
                    edge["incoming_block"] = cfg.indices.at(inst->incoming_blocks()[i / 2]) + 1;
                }
            }
        }
    }

    if (kind == GraphKind::PDG) {
        add_control_dependences(graph, fn, cfg, ids);
        add_memory_dependences(graph, fn, cfg, ids);
    }
    return graph.graph;
}

void bind_graphs(sol::state_view lua, sol::table lj) {
    auto graph = lua.create_table();
    for (auto const& [name, kind] : std::initializer_list<std::pair<char const*, GraphKind>>{
             {"cfg", GraphKind::CFG}, {"dfg", GraphKind::DFG}, {"pdg", GraphKind::PDG}}) {
        graph.set_function(name, [kind = kind](sol::object const& value, sol::this_state state) {
            return function_graph(state, checked_function(value), kind);
        });
    }
    lj["graph"] = graph;
}

sol::table bind_ljiterati(sol::state_view lua, std::shared_ptr<MacroRegistry> registry) {
    sol::table lj = lua.create_named_table("ljiterati");
    jiterati::vm::register_lua_api(lua.lua_state());
    bind_macros(lua, lj, std::move(registry));
    bind_emitter(lua, lj);
    bind_graphs(lua, lj);

    auto types = lua.create_table();
    for (auto const& entry : primitive_types) {
        types.set_function(entry.first, [name = entry.first] { return name; });
    }
    lj["type"] = types;

    auto runtime = lua.create_table();
    runtime.set_function("version", [] { return "Jiterati Lua Bridge 0.1.0"; });
    runtime.set_function("arch", host_arch);
    runtime.set_function("os", host_os);
    lj["runtime"] = runtime;

    sol::table loaded = lua.registry()[LUA_LOADED_TABLE].get_or_create<sol::table>();
    loaded["ljiterati"] = lj;
    return lj;
}

} // namespace

void LuaRuntime::bind_api() {
    bind_ljiterati(*lua_, registry_);
}

void register_ljiterati(sol::state& lua, MacroRegistry& registry) {
    bind_ljiterati(lua, std::shared_ptr<MacroRegistry>(std::shared_ptr<MacroRegistry>{}, &registry));
}

void register_macro_api(sol::state& lua, MacroRegistry& registry) {
    auto lj = lua["ljiterati"].get_or_create<sol::table>();
    bind_macros(lua, lj, std::shared_ptr<MacroRegistry>(std::shared_ptr<MacroRegistry>{}, &registry));
}

} // namespace jiterati

extern "C" int luaopen_ljiterati(lua_State* state) {
    try {
        auto module = jiterati::bind_ljiterati(sol::state_view(state), std::make_shared<jiterati::MacroRegistry>());
        return module.push(state);
    } catch (std::exception const& error) {
        lua_pushstring(state, error.what());
    }
    return lua_error(state);
}
