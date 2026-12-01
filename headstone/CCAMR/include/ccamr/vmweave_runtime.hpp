#pragma once
/// @file vmweave_runtime.hpp
/// @implstring Header-only C++17 VMWeave dispatch over verified tape cells.
/// The generated switch selects statically bound opcode handlers. Values,
/// frames, upvalues, GC, errors and coroutine continuations share CCAMR's
/// execution core. The bytecode projection supplies validation and frame
/// metadata; instructions in tape-owned frames are fetched from the tape.
#include "tape.hpp"
#include "value.hpp"
#include "vm.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace ccamr {
namespace vmweave {

namespace detail {

inline std::int64_t bits_to_i64(std::uint64_t bits) noexcept {
    std::int64_t out = 0;
    static_assert(sizeof out == sizeof bits, "int64/uint64 mismatch");
    std::memcpy(&out, &bits, sizeof out);
    return out;
}

inline std::uint64_t i64_to_bits(std::int64_t value) noexcept {
    std::uint64_t out = 0;
    std::memcpy(&out, &value, sizeof out);
    return out;
}

} // namespace detail

// Keep the wrapping helpers consistent with the shared execution core.
using ccamr::wrap_add;
using ccamr::wrap_sub;
using ccamr::wrap_mul;
using ccamr::wrap_neg;

inline std::int64_t wrap_idiv(std::int64_t a, std::int64_t b, bool& ok) noexcept {
    std::int64_t out = 0;
    ok = ccamr::wrap_idiv(a, b, out);
    return out;
}

inline std::int64_t wrap_mod(std::int64_t a, std::int64_t b, bool& ok) noexcept {
    std::int64_t out = 0;
    ok = ccamr::wrap_imod(a, b, out);
    return out;
}

inline std::int64_t logical_shift(std::int64_t value, std::int64_t count) noexcept {
    return ccamr::wrap_shiftl(value, count);
}

/// Optional tagged value ABI helpers; tape execution itself uses rooted `Value`s.
enum class VmTag : std::uint8_t {
    nil, boolean, integer, floating, string_handle, table_handle,
    function_handle, userdata_handle, thread_handle, lightuserdata_handle
};

struct VmCell {
    VmTag tag = VmTag::nil;
    std::uint64_t payload = 0;

    static VmCell make_nil() noexcept { return {}; }
    static VmCell make_boolean(bool b) noexcept {
        return {VmTag::boolean, b ? std::uint64_t(1) : std::uint64_t(0)};
    }
    static VmCell make_integer(std::int64_t v) noexcept {
        return {VmTag::integer, detail::i64_to_bits(v)};
    }
    static VmCell make_floating(double v) noexcept {
        VmCell c{VmTag::floating, 0};
        static_assert(sizeof(double) == sizeof c.payload, "double size");
        std::memcpy(&c.payload, &v, sizeof v);
        return c;
    }
    static VmCell make_handle(VmTag tag, std::uint64_t handle) noexcept {
        return {tag, handle};
    }
    bool is_number() const noexcept {
        return tag == VmTag::integer || tag == VmTag::floating;
    }
    bool as_boolean() const noexcept { return payload != 0; }
    std::int64_t as_integer() const noexcept { return detail::bits_to_i64(payload); }
    double as_floating() const noexcept {
        double out = 0;
        std::memcpy(&out, &payload, sizeof out);
        return out;
    }
    double as_number() const noexcept {
        return tag == VmTag::integer ? static_cast<double>(as_integer()) : as_floating();
    }
};

/// Encode a value without storing host pointers in cells. The caller owns the
/// handle mapping and supplies 1-based indices for strings and objects.
inline bool encode_value(const Value& value, std::uint64_t string_handle,
                         std::uint64_t object_handle, VmCell& out) noexcept {
    const std::string_view type = value.type();
    if (type == "nil") { out = VmCell::make_nil(); return true; }
    if (type == "boolean") { out = VmCell::make_boolean(value.truthy()); return true; }
    if (const auto* i = value.as_integer()) { out = VmCell::make_integer(*i); return true; }
    if (const auto* d = value.as_float()) {
        out = VmCell::make_floating(*d);
        return true;
    }
    if (type == "string") {
        if (string_handle == 0) return false;
        out = VmCell::make_handle(VmTag::string_handle, string_handle);
        return true;
    }
    if (object_handle == 0) return false;
    if (type == "table") { out = VmCell::make_handle(VmTag::table_handle, object_handle); return true; }
    if (type == "function") { out = VmCell::make_handle(VmTag::function_handle, object_handle); return true; }
    if (type == "userdata") { out = VmCell::make_handle(VmTag::userdata_handle, object_handle); return true; }
    if (type == "thread") { out = VmCell::make_handle(VmTag::thread_handle, object_handle); return true; }
    return false;
}

inline bool cell_valid(const VmCell& cell, std::uint64_t handle_limit) noexcept {
    switch (cell.tag) {
    case VmTag::nil: case VmTag::boolean: case VmTag::integer:
    case VmTag::floating: case VmTag::lightuserdata_handle:
        return true;
    default:
        return cell.payload >= 1 && cell.payload <= handle_limit;
    }
}

enum class TapePath {
    cell_interpreter,   ///< legacy hand-written tape interpreter
    reference_machine, ///< legacy decoded-tape execution
    generated_dispatch,
    mixed_dispatch     ///< separately loaded bytecode also executed
};

/// Per-run counters. Steps/safepoints count only tape-owned instructions.
struct TapeStats {
    std::size_t steps = 0;
    std::size_t safepoints = 0;
    /// Number of instructions in the main tape prototype.
    std::size_t decoded = 0;
    TapePath path = TapePath::generated_dispatch;
    /// Reference steps for separately loaded bytecode, never for tape code.
    std::size_t fallbacks = 0;
};

class TapeExecutor {
public:
    explicit TapeExecutor(Limits limits = {}) : limits_(limits) {}

    Value run(const Program& program, TapeStats* stats = nullptr) const {
        if (stats) *stats = {};
        return run(lower_to_tape(program, limits_), stats);
    }

    Value run(const Tape& tape, TapeStats* stats = nullptr) const {
        TapeStats local;
        TapeStats& counts = stats ? *stats : local;
        counts = {};
        const Program projection = tape_detail::project_tape(tape, limits_);
        State state;
        state.set_limits(limits_);
        DispatchContext context{tape, projection, counts};
        // Machine construction verifies the projection before it can create a
        // frame. The generated dispatcher never fetches its instructions.
        vm_detail::Machine machine(state, projection, limits_);
        machine.tape_context_ = &context;
        machine.tape_step_ = step_tape;
        counts.decoded = tape.functions[tape.main].code.size();
        return vm_detail::retain_execution_result(machine.execute_program());
    }

private:
    struct DispatchContext {
        const Tape& tape;
        const Program& projection;
        TapeStats& stats;
    };

    static bool step_tape(void* opaque, vm_detail::Machine& machine, CallFrame& frame) {
        auto& context = *static_cast<DispatchContext*>(opaque);
        if (frame.proto_index >= context.projection.functions.size() ||
            frame.proto != &context.projection.functions[frame.proto_index]) {
            context.stats.path = TapePath::mixed_dispatch;
            ++context.stats.fallbacks;
            return false;
        }
        const auto& code = context.tape.functions[frame.proto_index].code;
        if (frame.pc >= code.size()) machine.fail(frame.call_span, "instruction pointer out of range");
        const TapeInstruction& cell = code[frame.pc];
        machine.tick(cell.span);
        if (!generated::dispatch(cell.opcode, [&](auto handler) {
                constexpr ccamr_opcode opcode = decltype(handler)::value;
                constexpr TapeOperandMap map = tape_operand_map(opcode);
                static_assert(map.count == generated::opcode_info[opcode].operands,
                              "VMWeave operand mapping disagrees with generated arity");
                ++context.stats.steps;
                if constexpr (opcode == CCAMR_OP_SAFEPOINT) ++context.stats.safepoints;
                machine.execute_instruction<opcode>(
                    tape_detail::decode_instruction(cell, opcode, map), frame, cell.span);
            })) {
            machine.fail(cell.span, "invalid tape opcode");
        }
        return true;
    }

    Limits limits_;
};

inline Value run_tape(const Program& program, Limits limits = {}, TapeStats* stats = nullptr) {
    return TapeExecutor(limits).run(program, stats);
}

inline Value run_tape(const Tape& tape, Limits limits = {}, TapeStats* stats = nullptr) {
    return TapeExecutor(limits).run(tape, stats);
}

} // namespace vmweave
} // namespace ccamr
