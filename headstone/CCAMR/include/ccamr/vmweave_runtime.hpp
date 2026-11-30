#pragma once
/// @file vmweave_runtime.hpp
/// @implstring Hermetic, hand-written inline C++ execution subset for the
/// CCAMR bytecode tape ABI. `vmweave/ccamr_bytecode.lua` is the reviewed
/// VMWeave description of that ABI (pinned opcode numbers, operand arity,
/// flow, scalar state); VMWeave's generated C is *not* embedded here because
/// it defines external (non-inline) symbols and is therefore not ODR-safe as
/// a header (see docs/backends.md and vmweave/README.md for the reproduction
/// and the exact measurement). This header packages the same ABI by hand as
/// `inline` C++ and adds Lua 5.4 integer wrapping, which VMWeave's signed
/// `int64_t` arithmetic would make undefined/trapping. It executes *lowered
/// tapes* (`tape.hpp`: verified bytecode -> pinned ABI cells, structurally
/// validated before execution) with two engines over the same gated tape: a
/// hand-written cell interpreter for the side-effect-free value subset, and a
/// decoded-tape path through the reference machine for tables, calls,
/// closures/upvalues, varargs, metamethods, multi-results, errors and
/// coroutines. `TapeStats::path` reports which engine ran. It never emits
/// native code and makes no complete-Lua claim; unsupported tapes are rejected
/// by lowering/verification, and both engines are differential-tested against
/// `run()`.
#include "bytecode.hpp"
#include "diagnostic.hpp"
#include "generated_opcodes.hpp"
#include "tape.hpp"
#include "value.hpp"
#include "vm.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr {
namespace vmweave {

namespace detail {

/// Reinterpret unsigned bits as a signed integer without implementation-
/// defined conversion. The bit pattern is what Lua's two's-complement wrap
/// semantics require.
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

/// Lua 5.4 integer arithmetic: wrap modulo 2^64 (two's complement), never
/// undefined. VMWeave's generated handlers use plain signed `a+b`, `a*b`,
/// which is UB on overflow, so no generated handler is mapped directly.
// Delegates to value.hpp's reviewed two's-complement helpers so tape and
// reference evaluator cannot drift.
inline std::int64_t wrap_add(std::int64_t a, std::int64_t b) noexcept {
    return ccamr::wrap_add(a, b);
}
inline std::int64_t wrap_sub(std::int64_t a, std::int64_t b) noexcept {
    return ccamr::wrap_sub(a, b);
}
inline std::int64_t wrap_mul(std::int64_t a, std::int64_t b) noexcept {
    return ccamr::wrap_mul(a, b);
}
inline std::int64_t wrap_neg(std::int64_t a) noexcept {
    return ccamr::wrap_neg(a);
}

/// Lua `//`: floor division. `mininteger // -1` wraps to `mininteger`;
/// division by zero is an error (reported by the executor).
inline std::int64_t wrap_idiv(std::int64_t a, std::int64_t b, bool& ok) noexcept {
    std::int64_t out = 0;
    ok = ccamr::wrap_idiv(a, b, out);
    return out;
}

/// Lua `%`: floor modulo, result has the divisor's sign. `x % -1 == 0`.
inline std::int64_t wrap_mod(std::int64_t a, std::int64_t b, bool& ok) noexcept {
    std::int64_t out = 0;
    ok = ccamr::wrap_imod(a, b, out);
    return out;
}

/// Lua shifts are logical (zero filling) over 64-bit unsigned bits. A shift
/// count whose magnitude is >= 64 yields 0; a negative count shifts the other
/// way. `SHL`/`SHR` both use this helper with the operand order caller-chosen.
inline std::int64_t logical_shift(std::int64_t value, std::int64_t count) noexcept {
    return ccamr::wrap_shiftl(value, count);
}

/// Tagged 64-bit cell used by the tape ABI. No host pointer is ever stored:
/// heap values are 1-based safe handles validated by the host object model, so
/// a forked/generated VM cannot dereference raw memory. `payload` holds the
/// integer bits, IEEE-754 double bits, 0/1 for booleans, or the handle index.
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
    /// Lua number-to-float coercion (integers are exactly representable only
    /// up to 2^53; conversion follows the standard double conversion).
    double as_number() const noexcept {
        return tag == VmTag::integer
                   ? static_cast<double>(as_integer())
                   : as_floating();
    }
};

/// Encode a `ccamr::Value` into a cell. Strings and objects become handles:
/// the caller supplies the handle index (1-based) and owns the mapping. A
/// handle of 0 with a handle tag is rejected by `cell_valid`.
inline bool encode_value(const Value& value, std::uint64_t string_handle,
                         std::uint64_t object_handle, VmCell& out) noexcept {
    const std::string_view type = value.type();
    if (type == "nil") { out = VmCell::make_nil(); return true; }
    if (type == "boolean") { out = VmCell::make_boolean(value.truthy()); return true; }
    if (type == "number") {
        // Value exposes storage(); integer stays integer, float stays float.
        const auto& storage = value.storage();
        if (const auto* i = std::get_if<std::int64_t>(&storage)) {
            out = VmCell::make_integer(*i);
            return true;
        }
        if (const auto* d = std::get_if<double>(&storage)) {
            out = VmCell::make_floating(*d);
            return true;
        }
        return false;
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

/// A handle cell is valid only for a non-zero, in-range handle index.
inline bool cell_valid(const VmCell& cell, std::uint64_t handle_limit) noexcept {
    switch (cell.tag) {
    case VmTag::nil: case VmTag::boolean: case VmTag::integer:
    case VmTag::floating: case VmTag::lightuserdata_handle:
        return true;
    default:
        return cell.payload >= 1 && cell.payload <= handle_limit;
    }
}

} // namespace vmweave
} // namespace ccamr

namespace ccamr {
namespace vmweave {

/// Which engine actually executed a tape. `cell_interpreter` is the reviewed
/// hand-written tape-cell executor; `reference_machine` means the validated
/// tape was decoded back to verified bytecode and run by the reference
/// interpreter because the program used a construct the cell executor does not
/// implement (tables, calls, closures, varargs, metamethods, multi-results,
/// coroutines, to-be-closed unwinding). Both paths consume a `verify_tape`
/// gated tape; the second shares object/frame semantics with `run()`.
enum class TapePath { cell_interpreter, reference_machine };

/// Counters for one tape run; deterministic and allocation-free.
struct TapeStats {
    std::size_t steps = 0;
    std::size_t safepoints = 0;
    /// Number of tape instructions decoded for the executed (main) frame.
    std::size_t decoded = 0;
    /// Engine that produced the returned value (or the reported error).
    TapePath path = TapePath::cell_interpreter;
    /// Times the cell interpreter deferred to the reference machine.
    std::size_t fallbacks = 0;
};

namespace detail {

inline Value arithmetic(ccamr::ArithOp op, const Value& a, const Value& b, Span where) {
    return ccamr::arith(op, a, b, where);
}

/// Map a real opcode to the raw arithmetic operation it performs, if any.
/// Metamethod dispatch is *not* performed: values without numeric operands
/// fail explicitly instead of silently producing nil.
inline bool arith_opcode(std::uint32_t opcode, ccamr::ArithOp& out) noexcept {
    switch (opcode) {
    case CCAMR_OP_ADD: out = ccamr::ArithOp::add; return true;
    case CCAMR_OP_SUB: out = ccamr::ArithOp::sub; return true;
    case CCAMR_OP_MUL: out = ccamr::ArithOp::mul; return true;
    case CCAMR_OP_DIV: out = ccamr::ArithOp::div; return true;
    case CCAMR_OP_IDIV: out = ccamr::ArithOp::idiv; return true;
    case CCAMR_OP_MOD: out = ccamr::ArithOp::mod; return true;
    case CCAMR_OP_POW: out = ccamr::ArithOp::pow; return true;
    case CCAMR_OP_UNM: out = ccamr::ArithOp::unm; return true;
    case CCAMR_OP_BNOT: out = ccamr::ArithOp::bnot; return true;
    case CCAMR_OP_BAND: out = ccamr::ArithOp::band; return true;
    case CCAMR_OP_BOR: out = ccamr::ArithOp::bor; return true;
    case CCAMR_OP_BXOR: out = ccamr::ArithOp::bxor; return true;
    case CCAMR_OP_SHL: out = ccamr::ArithOp::shl; return true;
    case CCAMR_OP_SHR: out = ccamr::ArithOp::shr; return true;
    default: return false;
    }
}

} // namespace detail

/// Bounded executor for the *verified* CCAMR tape. It never allocates host
/// machine code. Two engines share the same gated tape:
///
///  * the reviewed hand-written cell interpreter below executes a side-effect
///    free value subset: NOP, LOADK/NIL/BOOL, MOVE, integer/float arithmetic
///    and bitwise ops with Lua 5.4 wrapping, unary minus/not, primitive
///    numeric/string comparisons, string LEN and CONCAT, JMP/BRANCH,
///    SAFEPOINT (counted) and single-result RETURN;
///  * when a tape needs tables, calls (including method/tail calls),
///    closures/upvalues, varargs, metamethod dispatch, multi-result lists,
///    coroutines or to-be-closed unwinding, the validated tape is decoded back
///    to verified bytecode (`tape_to_program`) and executed by the reference
///    machine, exactly like `run()`. This shares object/frame semantics rather
///    than duplicating a second object model; `TapeStats::path` reports it.
///
/// Both engines are bounded by `Limits`; unsupported *tapes* are still rejected
/// by `lower_to_tape`/`verify_tape` before either engine sees them. Native code
/// generation is not involved.
class TapeExecutor {
public:
    explicit TapeExecutor(Limits limits = {}) : limits_(limits) {}

    /// Lower verified bytecode into the tape ABI, then execute that tape. Every
    /// opcode here passed lowering, so an instruction the ABI cannot encode
    /// never reaches the runtime.
    Value run(const Program& program, TapeStats* stats = nullptr) const {
        return run(lower_to_tape(program, limits_), stats);
    }

    /// Validate the tape (`verify_tape`), then execute it with the cell
    /// interpreter or, when that engine reports an unimplemented construct,
    /// with the reference machine over the decoded tape. The tape, not a
    /// caller-provided Program, is the input.
    Value run(const Tape& tape, TapeStats* stats = nullptr) const {
        verify_tape(tape, limits_);
        TapeStats local;
        TapeStats& counts = stats ? *stats : local;
        try {
            return run_cells(tape, counts);
        } catch (const TapeUnsupported&) {
            ++counts.fallbacks;
        }
        counts.path = TapePath::reference_machine;
        return run_reference(tape);
    }

    /// Internal signal: the cell interpreter reached a construct it does not
    /// implement. It carries no observable effects, so the tape can be decoded
    /// and re-run by the reference machine.
    struct TapeUnsupported {};

private:
    /// Decode the validated tape back to bytecode and execute it with the
    /// reference interpreter. `tape_to_program` re-verifies the tape; the
    /// `Machine` verifies the decoded program before running.
    Value run_reference(const Tape& tape) const {
        return VM(limits_).execute(tape_to_program(tape, limits_));
    }

    Value run_cells(const Tape& tape, TapeStats& counts) const {
        if (tape.main >= tape.functions.size()) {
            throw Error({}, "vmweave: invalid main tape prototype index",
                        ErrorCategory::internal, tape.source_name);
        }
        const Prototype proto = decode_preview(tape.functions[tape.main]);
        if (proto.num_slots > limits_.stack) {
            throw Error({}, "vmweave: slot file exceeds Limits::stack",
                        ErrorCategory::limit, tape.source_name);
        }
        std::vector<Value> slots(static_cast<std::size_t>(proto.num_slots));
        std::size_t pc = 0;
        counts.decoded = proto.code.size();
        try {
        while (pc < proto.code.size()) {
            if (counts.steps >= limits_.instructions) {
                throw Error(span_at(proto, pc),
                            "vmweave: instruction budget exceeded",
                            ErrorCategory::limit, tape.source_name);
            }
            ++counts.steps;
            const Instruction& ins = proto.code[pc];
            const Span where = span_at(proto, pc);
            const bool advanced = execute(proto, ins, slots, pc, counts, where);
            if (advanced) ++pc;
        }
        } catch (const TapeReturn& done) {
            return done.value;
        }
        throw Error({}, "vmweave: tape fell off the end without RETURN",
                    ErrorCategory::internal, tape.source_name);
    }

    /// Decode one tape prototype into the bytecode-shaped view the handler
    /// switch consumes. The tape cells are the source of truth; this is the
    /// inverse of `lower_to_tape`'s field mapping.
    static Prototype decode_preview(const TapePrototype& fn) {
        Prototype out;
        out.name = fn.name;
        out.parent = fn.parent;
        out.num_params = fn.num_params;
        out.num_slots = fn.num_slots;
        out.max_stack = fn.max_stack;
        out.vararg = fn.vararg;
        out.constants = fn.constants;
        out.safepoints = tape_detail::to_bytecode_safepoints(fn.safepoints);
        out.regions = tape_detail::to_bytecode_regions(fn.regions);
        for (const TapeUpvalue& uv : fn.upvalues) {
            UpvalueDesc desc;
            desc.name = uv.name;
            desc.source = uv.source;
            desc.index = uv.index;
            out.upvalues.push_back(std::move(desc));
        }
        out.code.reserve(fn.code.size());
        out.spans.reserve(fn.code.size());
        for (const TapeInstruction& in : fn.code) {
            const TapeOperandMap map = tape_operand_map(in.opcode);
            Instruction decoded;
            decoded.op = static_cast<ccamr_opcode>(in.opcode);
            for (std::uint32_t i = 0; i < map.count; ++i) {
                const std::uint32_t word =
                    tape_detail::operand_to_word(in.operands[i]);
                switch (map.fields[i]) {
                case kFieldA: decoded.a = word; break;
                case kFieldB: decoded.b = word; break;
                case kFieldC: decoded.c = word; break;
                case kFieldD: decoded.d = word; break;
                case kFieldAux: decoded.aux = word; break;
                default: break;
                }
            }
            out.code.push_back(decoded);
            out.spans.push_back(in.span);
        }
        return out;
    }

    Limits limits_;

    static Span span_at(const Prototype& proto, std::size_t pc) noexcept {
        return pc < proto.spans.size() ? proto.spans[pc] : Span{};
    }

    static Value slot(const std::vector<Value>& slots, std::uint32_t index, Span where) {
        if (index >= slots.size()) {
            throw Error(where, "vmweave: slot operand out of range",
                        ErrorCategory::internal);
        }
        return slots[index];
    }

    /// Execute one instruction. Returns true when `pc` should advance; false
    /// for an explicit jump/branch that already set `pc`.
    static bool execute(const Prototype& proto, const Instruction& ins,
                        std::vector<Value>& slots, std::size_t& pc,
                        TapeStats& counts, Span where) {
        const std::uint32_t op = static_cast<std::uint32_t>(ins.op);
        if (op >= kOpcodeCount) {
            throw Error(where, "vmweave: unknown opcode", ErrorCategory::internal);
        }
        switch (ins.op) {
        case CCAMR_OP_NOP:
            return true;
        case CCAMR_OP_LOADK:
            if (ins.b >= proto.constants.size()) {
                throw Error(where, "vmweave: constant index out of range",
                            ErrorCategory::internal);
            }
            slots[ins.a] = proto.constants[ins.b];
            return true;
        case CCAMR_OP_LOADNIL:
            slots[ins.a] = Value();
            return true;
        case CCAMR_OP_LOADBOOL:
            slots[ins.a] = Value(ins.b != 0);
            return true;
        case CCAMR_OP_MOVE:
            slots[ins.a] = slot(slots, ins.b, where);
            return true;
        case CCAMR_OP_JMP:
            pc = ins.a;
            return false;
        case CCAMR_OP_BRANCH:
            pc = slot(slots, ins.a, where).truthy() ? ins.b : ins.c;
            return false;
        case CCAMR_OP_RETURN:
            if (is_open_count(ins.b) || ins.b != 1) {
                // Fixed/open multi-result lists are reference-machine
                // semantics; the cell engine has exactly one result.
                throw TapeUnsupported{};
            }
            return result(slot(slots, ins.a, where), where);
        case CCAMR_OP_SAFEPOINT:
            if (ins.a >= proto.safepoints.size()) {
                throw Error(where, "vmweave: safepoint index out of range",
                            ErrorCategory::internal);
            }
            ++counts.safepoints;
            return true;
        case CCAMR_OP_ERROR:
            // Let the reference machine format the canonical error value/text
            // instead of inventing a second error-message dialect.
            throw TapeUnsupported{};
        case CCAMR_OP_NOT:
            slots[ins.a] = Value(!slot(slots, ins.b, where).truthy());
            return true;
        case CCAMR_OP_LEN: {
            const Value v = slot(slots, ins.b, where);
            if (const std::string* str = v.as_string()) {
                slots[ins.a] = Value(static_cast<std::int64_t>(str->size()));
                return true;
            }
            // `__len` dispatch and table/userdata length are reference-machine
            // semantics.
            throw TapeUnsupported{};
        }
        case CCAMR_OP_CONCAT: {
            const Value b = slot(slots, ins.b, where);
            const Value c = slot(slots, ins.c, where);
            if (b.is_object() || c.is_object()) throw TapeUnsupported{};
            slots[ins.a] = value_concat(b, c, where);
            return true;
        }
        case CCAMR_OP_EQ: case CCAMR_OP_NE:
        case CCAMR_OP_LT: case CCAMR_OP_LE:
        case CCAMR_OP_GT: case CCAMR_OP_GE: {
            const Value b = slot(slots, ins.b, where);
            const Value c = slot(slots, ins.c, where);
            // Object identity/`__eq`/`__lt`/`__le` dispatch needs the machine.
            if (b.is_object() || c.is_object()) throw TapeUnsupported{};
            Value out;
            switch (ins.op) {
            case CCAMR_OP_EQ: out = Value(raw_equal(b, c)); break;
            case CCAMR_OP_NE: out = Value(!raw_equal(b, c)); break;
            case CCAMR_OP_LT: out = Value(value_less(b, c, where)); break;
            case CCAMR_OP_LE: out = Value(value_less_equal(b, c, where)); break;
            case CCAMR_OP_GT: out = Value(value_less(c, b, where)); break;
            default: out = Value(value_less_equal(c, b, where)); break;
            }
            slots[ins.a] = std::move(out);
            return true;
        }
        default: {
            ccamr::ArithOp arith_op = ccamr::ArithOp::add;
            if (detail::arith_opcode(op, arith_op)) {
                const bool unary = arith_op == ccamr::ArithOp::unm ||
                                   arith_op == ccamr::ArithOp::bnot;
                const Value b = slot(slots, ins.b, where);
                const Value c = unary ? Value() : slot(slots, ins.c, where);
                // `__add`/`__band`/... dispatch needs the reference machine.
                if (b.is_object() || c.is_object()) throw TapeUnsupported{};
                slots[ins.a] = detail::arithmetic(arith_op, b, c, where);
                return true;
            }
            // Tables, calls, closures, varargs, coroutines, tbc and every
            // other managed construct: defer to the reference machine, which
            // executes the same validated tape after decoding it.
            throw TapeUnsupported{};
        }
        }
    }

    static bool result(Value value, Span where) {
        (void)where;
        throw TapeReturn{std::move(value)};
    }

public:
    /// Internal control-flow signal carrying the single return value.
    struct TapeReturn {
        Value value;
    };
};

/// Convenience wrappers: lower+run bytecode, or validate+run a tape.
inline Value run_tape(const Program& program, Limits limits = {},
                      TapeStats* stats = nullptr) {
    return TapeExecutor(limits).run(program, stats);
}
inline Value run_tape(const Tape& tape, Limits limits = {},
                      TapeStats* stats = nullptr) {
    return TapeExecutor(limits).run(tape, stats);
}

} // namespace vmweave
} // namespace ccamr
