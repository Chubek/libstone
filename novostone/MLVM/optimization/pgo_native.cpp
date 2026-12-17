#include "pgo_native.h"

#include "../ilkern/detail.hpp"

#include <cstdint>
#include <map>
#include <utility>

namespace {

using namespace mlvm::ilkern::detail;
using Record = const mlvm_k_value *;
using BlockIndex = std::map<std::string_view, size_t>;

void require(bool valid, const char *message)
{
    if (!valid)
        throw std::invalid_argument(message);
}

bool is(Record value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

size_t target_index(const BlockIndex &indices, Record successor, Record target)
{
    const auto name = text(successor);
    require(!name.empty() && name == text(target), "terminator target must match its successor");
    const auto found = indices.find(name);
    require(found != indices.end(), "unknown successor label");
    return found->second;
}

std::string block_label(size_t index)
{
    return ".Lpgo_" + std::to_string(index);
}

struct Assembly {
    std::string source = ".text\n.globl mlvm_pgo_entry\nmlvm_pgo_entry:\n";
    long long conditional_branches = 0;
    long long unconditional_jumps = 0;
    long long fallthroughs = 0;

    void transfer(size_t target, size_t next)
    {
        if (target == next) {
            ++fallthroughs;
        } else {
            source += "    jmp " + block_label(target) + "\n";
            ++unconditional_jumps;
        }
    }
};

void emit_block(Assembly &out, const BlockIndex &indices, Record block, size_t index,
                std::string_view parameter)
{
    const auto body = get(block, "instructions");
    require(is(body, MLVM_K_ARRAY) && !body->as.array.len, "block instructions must be an empty array");
    const auto successors = get(block, "successors");
    require(is(successors, MLVM_K_ARRAY), "successors must be an array");
    const auto &targets = successors->as.array;
    const auto term = get(block, "terminator");
    const auto op = text(get(term, "op"));
    // The first position beyond the array cannot match any resolved target.
    const size_t next = index + 1;
    out.source += block_label(index) + ":\n";

    if (op == "ret" || op == "return") {
        require(!targets.len, "return cannot have successors");
        const auto value = get(term, "value");
        if (is(value, MLVM_K_INTEGER)) {
            require(std::in_range<std::int64_t>(value->as.integer), "return literal must fit in i64");
            out.source += "    movabs rax, " + std::to_string(value->as.integer) + "\n";
        } else {
            require(text(value) == parameter, "return value must be an i64 integer or the parameter");
            out.source += "    mov rax, rdi\n";
        }
        out.source += "    ret\n";
    } else if (op == "jump" || op == "br") {
        require(targets.len == 1, "unconditional branch must have one successor");
        auto target = get(term, "target");
        if (op == "br") {
            const auto operands = get(term, "operands");
            require(is(operands, MLVM_K_ARRAY) && operands->as.array.len == 1,
                    "br must name one target in operands");
            target = operands->as.array.items[0];
        }
        out.transfer(target_index(indices, targets.items[0], target), next);
    } else if (op == "cond_br") {
        require(targets.len == 2, "cond_br must have two ordered successors");
        require(text(get(term, "condition")) == parameter, "cond_br must test the parameter");
        const auto on_true = target_index(indices, targets.items[0], get(term, "true_target"));
        const auto on_false = target_index(indices, targets.items[1], get(term, "false_target"));
        require(on_true != on_false, "cond_br targets must be distinct");

        out.source += "    test rdi, rdi\n";
        ++out.conditional_branches;
        if (on_true == next) {
            out.source += "    je " + block_label(on_false) + "\n";
            ++out.fallthroughs;
        } else {
            out.source += "    jne " + block_label(on_true) + "\n";
            out.transfer(on_false, next);
        }
    } else {
        throw std::invalid_argument("block requires a supported explicit terminator");
    }
}

Value emit(Record function)
{
    require(!text(get(function, "name")).empty(), "function must have a nonempty name");
    const auto params = get(function, "params");
    require(is(params, MLVM_K_ARRAY) && params->as.array.len == 1,
            "function must have exactly one parameter");
    const auto parameter = text(params->as.array.items[0]);
    require(!parameter.empty(), "parameter must be a nonempty string");

    const auto block_array = get(function, "blocks");
    require(is(block_array, MLVM_K_ARRAY) && block_array->as.array.len,
            "function must have a nonempty blocks array");
    const auto &blocks = block_array->as.array;
    BlockIndex indices;
    for (size_t i = 0; i < blocks.len; ++i) {
        const auto name = text(get(blocks.items[i], "name"));
        require(!name.empty(), "block must have a nonempty name");
        require(indices.emplace(name, i).second, "duplicate block label");
    }
    require(text(get(function, "entry")) == text(get(blocks.items[0], "name")),
            "entry must be the first block");

    Assembly out;
    for (size_t i = 0; i < blocks.len; ++i)
        emit_block(out, indices, blocks.items[i], i, parameter);
    out.source += ".section .note.GNU-stack,\"\",@progbits\n";

    auto result = object();
    put(result.get(), "assembly", string(out.source));
    put(result.get(), "conditional_branches", integer(out.conditional_branches));
    put(result.get(), "unconditional_jumps", integer(out.unconditional_jumps));
    put(result.get(), "fallthroughs", integer(out.fallthroughs));
    return result;
}

Value envelope(Value value, const char *error = nullptr)
{
    auto result = object();
    put(result.get(), "status", string(error ? "error" : "ok"));
    put(result.get(), "operation", string("pgo_emit_amd64"));
    put(result.get(), "value", std::move(value));
    auto diagnostics = array();
    if (error) {
        auto diagnostic = object();
        put(diagnostic.get(), "code", string("unsupported-function"));
        put(diagnostic.get(), "severity", string("error"));
        put(diagnostic.get(), "message", string(error));
        push(diagnostics.get(), std::move(diagnostic));
    }
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

} // namespace

extern "C" mlvm_k_value *mlvm_pgo_emit_amd64(const mlvm_k_value *function)
{
    try {
        try {
            return envelope(emit(function)).release();
        } catch (const std::invalid_argument &error) {
            return envelope(clone(nullptr), error.what()).release();
        }
    } catch (const std::exception &) {
        return nullptr;
    }
}
