#include "sequentir/mlvm.hpp"
#include "mlvm_backend.hpp"
#include "worker2_verify.hpp"

#include <MLVM/ir/ir.h>
#include <ccamr/serialize.hpp>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

namespace sequentir {
namespace {
namespace ir = ccamr::ir;
using ir::Op;
using Word = std::int32_t;
using Value = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;
using Module = std::unique_ptr<mlvm_ir_module, decltype(&mlvm_ir_free)>;
constexpr auto u32_mask = std::numeric_limits<std::uint32_t>::max();
constexpr auto register_limit = ccamr::Limits{}.stack;

std::string_view text(const mlvm_k_value* value) {
    return value && value->kind == MLVM_K_STRING ? value->as.string : "";
}

Value step(const char* operation, const mlvm_ir_module* input,
           const mlvm_k_value* payload = nullptr, mlvm_ir_module** output = nullptr) {
    Value result(mlvm_ir_run(operation, input, payload, output), mlvm_k_free);
    if (text(mlvm_k_get(result.get(), "status")) == "ok") return result;

    std::string message = std::string("MLVM ") + operation + " failed";
    const auto* diagnostics = mlvm_k_get(result.get(), "diagnostics");
    if (diagnostics && diagnostics->kind == MLVM_K_ARRAY) {
        for (std::size_t i = 0; i < diagnostics->as.array.len; ++i) {
            const auto* diagnostic = diagnostics->as.array.items[i];
            if (text(mlvm_k_get(diagnostic, "severity")) == "error") {
                message += " [" + std::string(text(mlvm_k_get(diagnostic, "code"))) + "]: ";
                message += text(mlvm_k_get(diagnostic, "message"));
                break;
            }
        }
    }
    throw Error(message);
}

Module module_step(const char* operation, const mlvm_ir_module* input,
                   const mlvm_k_value* payload = nullptr) {
    mlvm_ir_module* output = nullptr;
    step(operation, input, payload, &output);
    return Module(output, mlvm_ir_free);
}

Module load(std::string_view artifact) {
    if (artifact.size() > ir::kMaxSerializedBytes)
        throw Error("MLVM artifact exceeds the CCIR byte limit");
    constexpr char digits[] = "0123456789abcdef";
    std::string hex;
    hex.reserve(artifact.size() * 2);
    for (unsigned char byte : artifact) {
        hex += digits[byte >> 4];
        hex += digits[byte & 15];
    }
    Value payload(mlvm_k_new(MLVM_K_OBJECT), mlvm_k_free);
    if (!payload || !mlvm_k_put(payload.get(), "format", mlvm_k_string("ccamr-ir")) ||
        !mlvm_k_put(payload.get(), "encoding", mlvm_k_string("hex")) ||
        !mlvm_k_put(payload.get(), "bytes", mlvm_k_string(hex.c_str())))
        throw Error("could not allocate MLVM deserialize request");
    return module_step("deserialize", nullptr, payload.get());
}

const std::map<std::string, Op> scalar_ops = {
    {"copy", Op::move}, {"add", Op::add}, {"sub", Op::sub}, {"mul", Op::mul},
    {"and", Op::band}, {"or", Op::bor}, {"xor", Op::bxor},
    {"shl", Op::shl}, {"shr", Op::shr},
    {"eq", Op::eq}, {"ne", Op::ne}, {"lt", Op::lt}, {"le", Op::le},
    {"gt", Op::gt}, {"ge", Op::ge}
};

bool is_call(const Cut& cut) { return cut.op.rfind("call.", 0) == 0; }

class MlvmTarget final : public Target {
public:
    std::string name() const override { return "mlvm"; }
    unsigned latency(const Cut& cut) const override {
        if (is_call(cut)) return 8;
        if (cut.op == "mul") return 3;
        return 1;
    }
    std::string select(const Cut& cut) const override {
        const auto opcode = scalar_ops.find(cut.op);
        if (opcode != scalar_ops.end()) return ir::op_name(opcode->second);
        return is_call(cut) ? "call" : cut.op;
    }
};

void scalar_type(const Type& type, const std::string& location) {
    if (type.usage != Usage::unrestricted)
        throw Error("MLVM " + location + ": unsupported resource type " + type.str());
}

void legalize(const Program& program) {
    if (!program.externals.empty())
        throw Error("MLVM external '" + program.externals.front().name +
                    "': foreign calls are not supported");
    for (const auto& function : program.functions) {
        scalar_type(function.result, function.name + " result");
        for (const auto& join : function.joins) {
            const auto location = function.name + "/" + join.name;
            for (const auto& param : join.params)
                scalar_type(param.type, location + " parameter " + param.name);
            for (const auto& cut : join.cuts) {
                const auto where = location + " cut " + cut.into.name;
                if (!is_call(cut) && effectful(cut))
                    throw Error("MLVM " + where + ": unsupported resource operation " + cut.op);
                scalar_type(cut.into.type, where);
            }
        }
    }
}

using FunctionIndices = std::map<std::string, Word>;

void emit(ir::Block& block, Op op, Word a = 0, Word b = 0, Word c = 0, Word aux = 0) {
    block.instructions.push_back({op, a, b, c, aux, {}});
}

void move(ir::Block& block, Word dest, Word source) {
    if (dest != source) emit(block, Op::move, dest, source);
}

ir::Block& add_block(ir::Proto& proto, std::string label = {}) {
    if (proto.blocks.size() >= ccamr::Limits{}.instructions)
        throw Error("MLVM " + proto.name + ": block count exceeds CCAMR limits");
    auto& block = proto.blocks.emplace_back();
    block.id = static_cast<std::uint32_t>(proto.blocks.size() - 1);
    block.label = std::move(label);
    return block;
}

class ScalarModule {
    ir::Module module_;
    std::map<std::uint32_t, Word> constants_;
public:
    void literal(ir::Block& block, Word dest, std::uint32_t value, bool boolean = false) {
        if (boolean) {
            emit(block, Op::loadbool, dest, static_cast<Word>(value));
            return;
        }
        auto [constant, inserted] = constants_.try_emplace(value, module_.constants.size());
        if (inserted) {
            ir::Constant entry;
            entry.kind = ir::ConstantKind::integer;
            entry.integer = value;
            module_.constants.push_back(std::move(entry));
        }
        emit(block, Op::loadk, dest, constant->second);
    }

    ir::Module lower(const Program&, const Schedule&, const Function& entry,
                     const std::vector<std::uint32_t>&);

private:
    ir::Proto lower_function(const Function& function,
                             const std::map<std::string, ScheduledJoin>& schedule,
                             const FunctionIndices& closure_slots);
};

ir::Proto ScalarModule::lower_function(const Function& function,
                                      const std::map<std::string, ScheduledJoin>& schedule,
                                      const FunctionIndices& closure_slots) {
    ir::Proto proto;
    proto.name = function.name;
    proto.parent = 0;
    proto.num_params = static_cast<std::uint32_t>(function.joins.front().params.size());

    // Each join uses the assigned local registers. Reserve a disjoint window
    // for literal materialization, outgoing arguments and edge copies.
    std::size_t locals = 0;
    std::size_t scratch_count = 3;
    std::map<std::string, Word> block_indices;
    for (const auto& join : function.joins) {
        locals = std::max(locals, schedule.at(join.name).slot_count);
        scratch_count = std::max(scratch_count, join.params.size());
        for (const auto& cut : join.cuts)
            if (is_call(cut)) scratch_count = std::max(scratch_count, 1 + cut.args.size());
    }
    if (scratch_count > register_limit || locals > register_limit - scratch_count)
        throw Error("MLVM " + function.name + ": register count exceeds CCAMR limits");
    const auto scratch = static_cast<Word>(locals);
    proto.num_registers = static_cast<std::uint32_t>(locals + scratch_count);
    const auto& entry = function.joins.front();
    const auto& entry_slots = schedule.at(entry.name).slots;
    bool needs_entry_copy = false;
    for (std::size_t i = 0; i < entry.params.size(); ++i)
        needs_entry_copy |= entry_slots.at(entry.params[i].name) != i;
    if (needs_entry_copy) {
        // CCAMR's call ABI writes parameters to registers 0..n-1. A custom
        // valid allocation may use different local slots for those bindings.
        auto& start = add_block(proto);
        for (Word i = 0; i < static_cast<Word>(entry.params.size()); ++i)
            move(start, scratch + i, i);
        for (Word i = 0; i < static_cast<Word>(entry.params.size()); ++i)
            move(start, static_cast<Word>(entry_slots.at(entry.params[i].name)), scratch + i);
        emit(start, Op::jmp, 1);
    }
    const auto first_join = proto.blocks.size();
    for (const auto& join : function.joins)
        block_indices.emplace(join.name, add_block(proto, join.name).id);

    FunctionIndices upvalue_indices;
    const auto emit_join = [&](const Join& join, ir::Block& block,
                               const ScheduledJoin& scheduled) {
        const auto slot = [&](const std::string& name) { return static_cast<Word>(scheduled.slots.at(name)); };
        const auto read = [&](ir::Block& into, const Operand& operand, Word temp) {
            if (!operand.literal()) return slot(operand.text);
            literal(into, temp, operand.number(), operand.literal_type().boolean());
            return temp;
        };
        for (auto index : scheduled.order) {
            const auto& cut = join.cuts[index];
            const auto dest = slot(cut.into.name);
            Op opcode;
            if (!ir::op_from_name(scheduled.selected[index], opcode))
                throw Error("MLVM " + function.name + "/" + join.name +
                            ": unsupported opcode " + scheduled.selected[index]);
            if (opcode == Op::call) {
                const auto callee = cut.op.substr(5);
                auto [upvalue, inserted] = upvalue_indices.try_emplace(callee, proto.upvalues.size());
                if (inserted)
                    proto.upvalues.push_back({callee, ir::UpvalueSource::parent_register,
                        static_cast<std::uint32_t>(closure_slots.at(callee))});
                emit(block, Op::getupval, scratch, upvalue->second);
                for (Word i = 0; i < static_cast<Word>(cut.args.size()); ++i) {
                    const auto arg = scratch + 1 + i;
                    move(block, arg, read(block, cut.args[i], arg));
                }
                emit(block, Op::safepoint);
                emit(block, Op::call, dest, scratch, 1, static_cast<Word>(cut.args.size()));
                continue;
            }
            const auto lhs = read(block, cut.args[0], scratch);
            if (opcode == Op::move) {
                move(block, dest, lhs);
                continue;
            }
            auto rhs = read(block, cut.args[1], scratch + 1);
            if (opcode == Op::shl || opcode == Op::shr) {
                literal(block, scratch + 2, 31);
                emit(block, Op::band, scratch + 1, rhs, scratch + 2);
                rhs = scratch + 1;
            }
            emit(block, opcode, dest, lhs, rhs);
            // CCAMR wraps integer arithmetic modulo 2^64. The low 32 bits
            // give the required u32 value even for products beyond INT64_MAX.
            if (opcode == Op::add || opcode == Op::sub || opcode == Op::mul || opcode == Op::shl) {
                literal(block, scratch, u32_mask);
                emit(block, Op::band, dest, dest, scratch);
            }
        }
        const auto transfer = [&](ir::Block& from, const Edge& edge) {
            const auto target_index = block_indices.at(edge.target);
            const auto& target = function.joins[target_index - first_join];
            const auto& slots = schedule.at(edge.target).slots;
            for (Word i = 0; i < static_cast<Word>(edge.args.size()); ++i)
                move(from, scratch + i, read(from, edge.args[i], scratch + i));
            for (Word i = 0; i < static_cast<Word>(edge.args.size()); ++i)
                move(from, static_cast<Word>(slots.at(target.params[i].name)), scratch + i);
            emit(from, Op::jmp, target_index);
        };
        const auto& exit = join.exit;
        if (exit.kind == Transfer::Kind::ret)
            emit(block, Op::return_, read(block, exit.value, scratch), 1);
        else if (exit.kind == Transfer::Kind::jump)
            transfer(block, exit.yes);
        else {
            // Separate edge blocks select the right parallel copy even when
            // both arms of the branch target the same continuation.
            const auto condition = read(block, exit.value, scratch);
            const auto on_true = static_cast<Word>(proto.blocks.size());
            emit(block, Op::branch, condition, on_true, on_true + 1);
            transfer(add_block(proto), exit.yes);
            transfer(add_block(proto), exit.no);
        }
    };
    for (std::size_t i = 0; i < function.joins.size(); ++i)
        emit_join(function.joins[i], proto.blocks[first_join + i], schedule.at(function.joins[i].name));
    if (!proto.upvalues.empty()) proto.gc_roots.push_back({0, proto.num_registers});
    return proto;
}

ir::Module ScalarModule::lower(const Program& program, const Schedule& schedule,
                               const Function& entry, const std::vector<std::uint32_t>& args) {
    module_.source_name = "=(SequentIR)";
    const auto count = program.functions.size();
    if (count >= register_limit || args.size() > register_limit - count - 1)
        throw Error("MLVM entry wrapper: register count exceeds CCAMR limits");
    FunctionIndices closure_slots;
    for (std::size_t i = 0; i < count; ++i)
        closure_slots.emplace(program.functions[i].name, static_cast<Word>(i));

    ir::Proto wrapper;
    wrapper.name = "sequentir_entry";
    const auto call_base = static_cast<Word>(count);
    wrapper.num_registers = static_cast<std::uint32_t>(count + 1 + args.size());
    auto& block = add_block(wrapper);
    // Captured slots are shared with the wrapper. Initialize them before
    // constructing any closure, and fill all slots before invoking entry.
    for (Word i = 0; i < call_base; ++i) emit(block, Op::loadnil, i);
    for (Word i = 0; i < call_base; ++i) emit(block, Op::closure, i, i + 1);
    move(block, call_base, closure_slots.at(entry.name));
    for (Word i = 0; i < static_cast<Word>(args.size()); ++i)
        literal(block, call_base + 1 + i, args[i], entry.joins.front().params[i].type.boolean());
    wrapper.gc_roots.push_back({0, wrapper.num_registers});
    emit(block, Op::safepoint);
    emit(block, Op::call, call_base, call_base, 1, static_cast<Word>(args.size()));
    emit(block, Op::return_, call_base, 1);

    module_.protos.push_back(std::move(wrapper));
    for (const auto& function : program.functions)
        module_.protos.push_back(lower_function(function, schedule.at(function.name), closure_slots));
    return std::move(module_);
}

class MlvmBackend final : public Backend {
    std::optional<std::string> entry_;
    std::vector<std::uint32_t> args_;
public:
    MlvmBackend() = default;
    MlvmBackend(std::string entry, std::vector<std::uint32_t> args)
        : entry_(std::move(entry)), args_(std::move(args)) {}

    std::string emit(const Program& program, const Target& target, const Schedule& schedule) const override {
        if (target.name() != "mlvm") throw Error("MLVM backend requires the mlvm target");
        worker2::verify_allocated_schedule(program, MlvmTarget{}, schedule);
        legalize(program);
        const auto entry = entry_ ? std::find_if(program.functions.begin(), program.functions.end(),
            [&](const Function& function) { return function.name == *entry_; }) : program.functions.begin();
        if (entry == program.functions.end()) throw Error("MLVM unknown entry function " + *entry_);
        const auto& params = entry->joins.front().params;
        if (params.size() != args_.size())
            throw Error("MLVM " + entry->name + ": entry argument arity mismatch");
        for (std::size_t i = 0; i < args_.size(); ++i)
            if (params[i].type.boolean() && args_[i] > 1)
                throw Error("MLVM " + entry->name + ": invalid bool argument " + params[i].name);

        std::string artifact;
        try {
            const auto bytes = ir::serialize(ScalarModule{}.lower(program, schedule, *entry, args_));
            artifact.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        } catch (const ccamr::Error& error) {
            throw Error(std::string("MLVM semantic IR: ") + error.what());
        }
        const auto semantic = load(artifact);
        // The serialized artifact must be accepted by the real MLVM bytecode
        // compiler, including its verifier, before it can leave this backend.
        module_step("lower", semantic.get());
        return artifact;
    }
};
} // namespace

namespace mlvm_backend {
std::unique_ptr<Target> make_target() { return std::make_unique<MlvmTarget>(); }
std::unique_ptr<Backend> make_backend() { return std::make_unique<MlvmBackend>(); }
} // namespace mlvm_backend

std::string compile_mlvm(const Program& program, const std::string& entry,
                         const std::vector<std::uint32_t>& args, const PipelineOptions& options) {
    return compile(program, MlvmTarget{}, MlvmBackend(entry, args), options);
}

std::uint32_t execute_mlvm(std::string_view artifact) {
    const auto semantic = load(artifact);
    const auto bytecode = module_step("lower", semantic.get());
    const auto result = step("execute", bytecode.get());
    const auto* scalar = mlvm_k_get(result.get(), "value");
    const auto type = text(mlvm_k_get(scalar, "type"));
    const auto* value = mlvm_k_get(scalar, "value");
    if (value && type == "bool" && value->kind == MLVM_K_BOOL)
        return value->as.boolean != 0;
    if (value && type == "i64" && value->kind == MLVM_K_INTEGER &&
        value->as.integer >= 0 && static_cast<unsigned long long>(value->as.integer) <= u32_mask)
        return static_cast<std::uint32_t>(value->as.integer);
    throw Error("MLVM execution did not return a u32 or bool result");
}
} // namespace sequentir
