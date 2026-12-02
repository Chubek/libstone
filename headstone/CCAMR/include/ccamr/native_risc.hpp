#pragma once
/// @file native_risc.hpp
/// @implstring AArch64 AAPCS64 and RV64 LP64D Linux scalar native lowering.
/// Verified bytecode becomes position-independent machine code with native
/// control flow, slot operations and integer/double arithmetic fast paths.
/// Shared scalar helpers run through a context pointer, with no VM dispatch.
/// Emit on any LP64 host; execute on the matching little-endian Linux host.
#include "native_amd64.hpp"
#include "native_risc_isa.hpp"

#include <algorithm>
#include <memory>
#include <type_traits>

#if defined(__linux__) && defined(__LP64__) && defined(__BYTE_ORDER__) && \
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && \
    (defined(__aarch64__) || (defined(__riscv) && __riscv_xlen == 64 && defined(__riscv_float_abi_double)))
#define CCAMR_NATIVE_RISC_HOST 1
#include <sys/mman.h>
#else
#define CCAMR_NATIVE_RISC_HOST 0
#endif

namespace ccamr::native_risc {

enum class ISA { aarch64, riscv64 };
using native_amd64::NativeValue;
using native_amd64::NativeTag;
using native_amd64::NativeStatus;
using native_amd64::NativeEntry;
using native_amd64::NativeFunctionCode;

/// Entry ABI v1: native_amd64::NativeEntry, called with &context.scalar.
/// The first member retains the existing scalar ABI and helper signatures.
/// `out_count` is the logical result count; only min(count, capacity) slots
/// are written. A caller requesting an open list must check `out_count`.
/// The function table contains one entry per prototype, in Program order.
/// All pointers are trusted and required when the corresponding count is nonzero
/// (context and out_count are always required). No exceptions cross native code.
struct NativeContext {
    native_amd64::NativeContext scalar;
    std::uint64_t slot_bytes_remaining = 0;
    std::uint64_t frames = 0;
};
static_assert(std::is_standard_layout<NativeContext>::value, "native context ABI");
static_assert(offsetof(NativeContext, scalar) == 0 &&
              offsetof(NativeContext, slot_bytes_remaining) == 224 &&
              offsetof(NativeContext, frames) == 232, "native context offsets");

inline bool host_supports_jit(ISA target) noexcept {
#if CCAMR_NATIVE_RISC_HOST && defined(__aarch64__)
    return target == ISA::aarch64;
#elif CCAMR_NATIVE_RISC_HOST && defined(__riscv_mul) && defined(__riscv_flen) && __riscv_flen >= 64
    return target == ISA::riscv64;
#else
    (void)target;
    return false;
#endif
}

namespace detail {

using ScalarContext = native_amd64::NativeContext;
using native_amd64::NativeCompare;
using native_amd64::detail::arith_for;
using native_amd64::detail::compare_for;
using native_amd64::detail::validate_prototype;

// Keep total generated stack usage bounded even when bytecode calls itself.
inline constexpr unsigned max_slots = 4096;
inline constexpr std::uint64_t max_frames = 256;
inline constexpr unsigned slot_bytes = sizeof(NativeValue);
inline constexpr unsigned frame_overhead = 80;
inline constexpr unsigned save_base = 32;
inline constexpr unsigned open_base = 0, open_count = 8, call_count = 16;
inline constexpr unsigned byte_offset(unsigned slot) { return slot * slot_bytes; }

template<typename Encoder>
struct Lowering : Encoder {
    using E = Encoder;
    using E::arg;
    using E::tmp0; using E::tmp1; using E::tmp2;
    using E::ctx; using E::slots; using E::out;
    using E::capacity; using E::count; using E::sp; using E::link; using E::zero;
    using E::label; using E::bind; using E::jump; using E::branch;
    using E::immediate; using E::add_imm; using E::integer; using E::move;
    using E::load; using E::store; using E::call;

    static constexpr unsigned saved[] = {ctx, slots, out, capacity, count, link};
    unsigned physical_slots;
    unsigned slot_storage;
    std::size_t exit = label(), limit = label(), bad_call = label();

    explicit Lowering(unsigned slot_count)
        : physical_slots(slot_count), slot_storage(byte_offset(slot_count)) {}

    void address_of(unsigned dst, unsigned base, unsigned offset) {
        if (offset <= 2047) {
            add_imm(dst, base, static_cast<int>(offset));
        } else {
            immediate(dst, offset);
            integer(IntegerOp::add, dst, base, dst);
        }
    }

    void copy_slot(unsigned dst_base, unsigned dst, unsigned src_base, unsigned src) {
        load(tmp2, src_base, src);
        store(tmp2, dst_base, dst);
        load(tmp2, src_base, src + 8);
        store(tmp2, dst_base, dst + 8);
    }

    void store_constant(unsigned dst, NativeValue value) {
        immediate(tmp0, value.tag);
        store(tmp0, slots, dst);
        immediate(tmp0, value.bits);
        store(tmp0, slots, dst + 8);
    }

    void test_equal(unsigned reg, unsigned value, Condition cond, std::size_t target) {
        immediate(tmp2, value);
        branch(cond, reg, tmp2, target);
    }

    void adjust_stack(bool allocate) {
        // Probe at intervals below a Linux page, keeping SP 16-byte aligned.
        unsigned remaining = slot_storage;
        while (remaining != 0) {
            const auto part = std::min(remaining, 2032u);
            add_imm(sp, sp, allocate ? -static_cast<int>(part) : static_cast<int>(part));
            if (allocate) store(zero, sp, 0);
            remaining -= part;
        }
    }

    void prologue(unsigned params) {
        this->entry_marker();
        const auto normal = label(), parameters = label();
        jump(normal);
        // A64's marker + B and RV64's AUIPC/JALR both occupy eight bytes.
        // Tail entry reuses this module's uniform frame and budget charge.
        this->tail_marker();
        jump(parameters);
        bind(normal);
        const auto exhausted = label();
        const auto enter = label();
        load(tmp0, arg(0), offsetof(NativeContext, slot_bytes_remaining));
        immediate(tmp1, slot_storage);
        branch(Condition::ult, tmp0, tmp1, exhausted);
        load(tmp2, arg(0), offsetof(NativeContext, frames));
        branch(Condition::eq, tmp2, zero, exhausted);
        integer(IntegerOp::sub, tmp0, tmp0, tmp1);
        store(tmp0, arg(0), offsetof(NativeContext, slot_bytes_remaining));
        add_imm(tmp2, tmp2, -1);
        store(tmp2, arg(0), offsetof(NativeContext, frames));
        jump(enter);
        bind(exhausted);
        immediate(tmp0, static_cast<unsigned>(NativeStatus::limit));
        store(tmp0, arg(0), offsetof(ScalarContext, status), false);
        move(arg(0), tmp0);
        this->ret();
        bind(enter);

        add_imm(sp, sp, -static_cast<int>(frame_overhead));
        for (unsigned i = 0; i < 6; ++i) store(saved[i], sp, save_base + i * 8);
        move(ctx, arg(0));
        move(out, arg(3));
        this->unsigned32(capacity, arg(4));
        move(count, arg(5));
        this->unsigned32(arg(2), arg(2));
        adjust_stack(true);
        move(slots, sp);
        bind(parameters);

        // Only parameters need initializing: verification proves all other
        // scalar reads have a definition on every reachable incoming path.
        for (unsigned param = 0; param < params; ++param) {
            const auto missing = label(), next = label();
            immediate(tmp0, param);
            branch(Condition::uge, tmp0, arg(2), missing);
            copy_slot(slots, byte_offset(param), arg(1), byte_offset(param));
            jump(next);
            bind(missing);
            store_constant(byte_offset(param), NativeValue::nil());
            bind(next);
        }
    }

    void epilogue() {
        bind(bad_call);
        set_status(NativeStatus::call_error);
        jump(exit);
        bind(limit);
        set_status(NativeStatus::limit);
        bind(exit);
        load(tmp0, ctx, offsetof(NativeContext, frames));
        add_imm(tmp0, tmp0, 1);
        store(tmp0, ctx, offsetof(NativeContext, frames));
        load(tmp0, ctx, offsetof(NativeContext, slot_bytes_remaining));
        immediate(tmp1, slot_storage);
        integer(IntegerOp::add, tmp0, tmp0, tmp1);
        store(tmp0, ctx, offsetof(NativeContext, slot_bytes_remaining));
        adjust_stack(false);
        for (unsigned i = 0; i < 6; ++i) load(saved[i], sp, save_base + i * 8);
        add_imm(sp, sp, frame_overhead);
        this->ret();
    }

    void set_status(NativeStatus status) {
        immediate(arg(0), static_cast<unsigned>(status));
        store(arg(0), ctx, offsetof(ScalarContext, status), false);
    }

    void step() {
        load(tmp0, ctx, offsetof(ScalarContext, steps));
        load(tmp1, ctx, offsetof(ScalarContext, step_limit));
        add_imm(tmp0, tmp0, 1);
        branch(Condition::eq, tmp0, zero, limit); // do not wrap UINT64_MAX
        store(tmp0, ctx, offsetof(ScalarContext, steps));
        branch(Condition::ult, tmp1, tmp0, limit);
    }

    void semantic_helper(unsigned offset, unsigned op, unsigned dst, unsigned lhs, unsigned rhs) {
        move(arg(0), ctx);
        address_of(arg(1), slots, dst);
        address_of(arg(2), slots, lhs);
        address_of(arg(3), slots, rhs);
        immediate(arg(4), op);
        load(tmp0, ctx, offset);
        call(tmp0);
        this->unsigned32(arg(0), arg(0));
        branch(Condition::ne, arg(0), zero, exit);
    }

    void arithmetic(ccamr_opcode opcode, unsigned dst, unsigned lhs, unsigned rhs) {
        const auto helper = label(), floating = label(), done = label();
        const bool unary = opcode == CCAMR_OP_UNM || opcode == CCAMR_OP_BNOT;
        if (unary) rhs = lhs;
        const bool integer_fast = opcode == CCAMR_OP_ADD || opcode == CCAMR_OP_SUB ||
                                  opcode == CCAMR_OP_MUL || opcode == CCAMR_OP_UNM ||
                                  opcode == CCAMR_OP_BNOT || opcode == CCAMR_OP_BAND ||
                                  opcode == CCAMR_OP_BOR || opcode == CCAMR_OP_BXOR;
        const bool float_fast = opcode == CCAMR_OP_ADD || opcode == CCAMR_OP_SUB ||
                                opcode == CCAMR_OP_MUL || opcode == CCAMR_OP_DIV;
        if (integer_fast) {
            const auto fallback = float_fast ? floating : helper;
            load(tmp0, slots, lhs, false);
            test_equal(tmp0, static_cast<unsigned>(NativeTag::integer), Condition::ne, fallback);
            if (!unary) {
                load(tmp0, slots, rhs, false);
                test_equal(tmp0, static_cast<unsigned>(NativeTag::integer), Condition::ne, fallback);
                load(tmp1, slots, rhs + 8);
            }
            load(tmp0, slots, lhs + 8);
            switch (opcode) {
            case CCAMR_OP_ADD: integer(IntegerOp::add, tmp0, tmp0, tmp1); break;
            case CCAMR_OP_SUB: integer(IntegerOp::sub, tmp0, tmp0, tmp1); break;
            case CCAMR_OP_MUL: integer(IntegerOp::mul, tmp0, tmp0, tmp1); break;
            case CCAMR_OP_UNM: integer(IntegerOp::sub, tmp0, zero, tmp0); break;
            case CCAMR_OP_BNOT:
                immediate(tmp1, UINT64_MAX);
                integer(IntegerOp::bit_xor, tmp0, tmp0, tmp1);
                break;
            case CCAMR_OP_BAND: integer(IntegerOp::bit_and, tmp0, tmp0, tmp1); break;
            case CCAMR_OP_BOR: integer(IntegerOp::bit_or, tmp0, tmp0, tmp1); break;
            case CCAMR_OP_BXOR: integer(IntegerOp::bit_xor, tmp0, tmp0, tmp1); break;
            default: break;
            }
            store(tmp0, slots, dst + 8);
            immediate(tmp0, static_cast<unsigned>(NativeTag::integer));
            store(tmp0, slots, dst);
            jump(done);
        }
        bind(floating);
        if (float_fast) {
            load(tmp0, slots, lhs, false);
            test_equal(tmp0, static_cast<unsigned>(NativeTag::floating), Condition::ne, helper);
            load(tmp0, slots, rhs, false);
            test_equal(tmp0, static_cast<unsigned>(NativeTag::floating), Condition::ne, helper);
            FloatOp op = FloatOp::div;
            if (opcode == CCAMR_OP_ADD) op = FloatOp::add;
            if (opcode == CCAMR_OP_SUB) op = FloatOp::sub;
            if (opcode == CCAMR_OP_MUL) op = FloatOp::mul;
            this->float_op(op, slots, dst + 8, lhs + 8, rhs + 8);
            immediate(tmp0, static_cast<unsigned>(NativeTag::floating));
            store(tmp0, slots, dst);
            jump(done);
        }
        bind(helper);
        semantic_helper(offsetof(ScalarContext, arith),
                        static_cast<unsigned>(arith_for(opcode)), dst, lhs, rhs);
        bind(done);
    }

    void truthy(unsigned src, std::size_t yes, std::size_t no) {
        load(tmp0, slots, src, false);
        branch(Condition::eq, tmp0, zero, no);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::boolean), Condition::ne, yes);
        load(tmp0, slots, src + 8);
        branch(Condition::ne, tmp0, zero, yes);
        jump(no);
    }

    void compare(ccamr_opcode opcode, unsigned dst, unsigned lhs, unsigned rhs) {
        const auto floating = label(), helper = label(), is_true = label();
        const auto store_bool = label(), done = label();
        const auto op = compare_for(opcode);
        const bool swapped = op == NativeCompare::gt || op == NativeCompare::le;
        const unsigned int_lhs = swapped ? rhs : lhs, int_rhs = swapped ? lhs : rhs;
        Condition condition = Condition::lt;
        if (op == NativeCompare::eq) condition = Condition::eq;
        if (op == NativeCompare::ne) condition = Condition::ne;
        if (op == NativeCompare::ge || op == NativeCompare::le) condition = Condition::ge;
        load(tmp0, slots, lhs, false);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::integer), Condition::ne, floating);
        load(tmp0, slots, rhs, false);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::integer), Condition::ne, floating);
        load(tmp0, slots, int_lhs + 8);
        load(tmp1, slots, int_rhs + 8);
        branch(condition, tmp0, tmp1, is_true);
        immediate(tmp0, 0);
        jump(store_bool);
        bind(is_true);
        immediate(tmp0, 1);
        jump(store_bool);

        bind(floating);
        load(tmp0, slots, lhs, false);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::floating), Condition::ne, helper);
        load(tmp0, slots, rhs, false);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::floating), Condition::ne, helper);
        if (op == NativeCompare::gt || op == NativeCompare::ge) {
            this->float_compare(op == NativeCompare::gt ? FloatCompare::lt : FloatCompare::le,
                                tmp0, slots, rhs + 8, lhs + 8);
        } else {
            constexpr FloatCompare conditions[] = {
                FloatCompare::eq, FloatCompare::ne, FloatCompare::lt, FloatCompare::le};
            this->float_compare(conditions[static_cast<unsigned>(op)],
                                tmp0, slots, lhs + 8, rhs + 8);
        }
        jump(store_bool);
        bind(helper);
        semantic_helper(offsetof(ScalarContext, compare), static_cast<unsigned>(op), dst, lhs, rhs);
        jump(done);
        bind(store_bool);
        store(tmp0, slots, dst + 8);
        immediate(tmp0, static_cast<unsigned>(NativeTag::boolean));
        store(tmp0, slots, dst);
        bind(done);
    }

    void emit_not(unsigned dst, unsigned src) {
        const auto yes = label(), no = label(), done = label();
        truthy(src, yes, no);
        bind(yes);
        store_constant(dst, NativeValue::boolean(false));
        jump(done);
        bind(no);
        store_constant(dst, NativeValue::boolean(true));
        bind(done);
    }

    void emit_call(const Instruction& in) {
        const unsigned dst = byte_offset(in.a);
        const unsigned callee = byte_offset(in.b);
        load(tmp0, slots, callee, false);
        test_equal(tmp0, static_cast<unsigned>(NativeTag::closure), Condition::ne, bad_call);
        load(tmp0, slots, callee + 8);
        load(tmp1, ctx, offsetof(ScalarContext, function_count), false);
        branch(Condition::uge, tmp0, tmp1, bad_call);
        load(tmp2, ctx, offsetof(ScalarContext, functions));
        for (unsigned i = 0; i < 3; ++i) integer(IntegerOp::add, tmp0, tmp0, tmp0);
        integer(IntegerOp::add, tmp2, tmp2, tmp0);
        load(tmp2, tmp2, 0);

        move(arg(0), ctx);
        address_of(arg(1), slots, callee + slot_bytes);
        immediate(arg(2), in.aux);
        if (in.op == CCAMR_OP_TAILCALL) {
            this->jump_tail(tmp2);
            return;
        }
        address_of(arg(3), slots, dst);
        const unsigned requested = in.c == kOpen ? physical_slots - in.a : in.c;
        immediate(arg(4), requested);
        address_of(arg(5), slots, byte_offset(physical_slots) + call_count);
        call(tmp2);
        this->unsigned32(arg(0), arg(0));
        branch(Condition::ne, arg(0), zero, exit);
        load(tmp0, slots, byte_offset(physical_slots) + call_count, false);
        if (in.c == kOpen) {
            immediate(tmp1, requested);
            branch(Condition::ult, tmp1, tmp0, limit);
            store(tmp0, slots, byte_offset(physical_slots) + open_count, false);
            immediate(tmp0, in.a);
            store(tmp0, slots, byte_offset(physical_slots) + open_base, false);
        } else if (in.c != 0) {
            const auto pad = label(), done = label();
            immediate(tmp1, in.c);
            branch(Condition::uge, tmp0, tmp1, done);
            integer(IntegerOp::sub, tmp1, tmp1, tmp0);
            for (unsigned i = 0; i < 4; ++i) integer(IntegerOp::add, tmp0, tmp0, tmp0);
            address_of(arg(1), slots, dst);
            integer(IntegerOp::add, arg(1), arg(1), tmp0);
            bind(pad);
            store(zero, arg(1), 0);
            store(zero, arg(1), 8);
            add_imm(arg(1), arg(1), slot_bytes);
            add_imm(tmp1, tmp1, -1);
            branch(Condition::ne, tmp1, zero, pad);
            bind(done);
        }
    }

    void emit_return(const Instruction& in) {
        if (in.b == kOpen) {
            load(tmp0, slots, byte_offset(physical_slots) + open_count, false);
            load(tmp1, slots, byte_offset(physical_slots) + open_base, false);
            integer(IntegerOp::add, tmp0, tmp0, tmp1);
            immediate(tmp1, in.a);
            integer(IntegerOp::sub, tmp0, tmp0, tmp1);
        } else {
            immediate(tmp0, in.b);
        }
        store(tmp0, count, 0, false);
        const auto clamped = label(), copy = label(), done = label();
        branch(Condition::uge, capacity, tmp0, clamped);
        move(tmp0, capacity);
        bind(clamped);
        branch(Condition::eq, tmp0, zero, done);
        address_of(arg(1), slots, byte_offset(in.a));
        move(arg(2), out);
        bind(copy);
        copy_slot(arg(2), 0, arg(1), 0);
        add_imm(arg(1), arg(1), slot_bytes);
        add_imm(arg(2), arg(2), slot_bytes);
        add_imm(tmp0, tmp0, -1);
        branch(Condition::ne, tmp0, zero, copy);
        bind(done);
        immediate(arg(0), 0);
        jump(exit);
    }

    bool lower(const Prototype& proto, NativeFunctionCode& result) {
        std::vector<std::size_t> labels;
        labels.reserve(proto.code.size());
        for (std::size_t pc = 0; pc < proto.code.size(); ++pc) labels.push_back(label());
        prologue(proto.num_params);
        for (std::size_t pc = 0; pc < proto.code.size(); ++pc) {
            const Instruction& in = proto.code[pc];
            const auto dst = byte_offset(in.a), lhs = byte_offset(in.b), rhs = byte_offset(in.c);
            bind(labels[pc]);
            step();
            switch (in.op) {
            case CCAMR_OP_NOP: case CCAMR_OP_SAFEPOINT: break;
            case CCAMR_OP_LOADK: {
                NativeValue value;
                native_amd64::to_native_value(proto.constants[in.b], value);
                store_constant(dst, value);
                break;
            }
            case CCAMR_OP_LOADNIL: store_constant(dst, NativeValue::nil()); break;
            case CCAMR_OP_LOADBOOL: store_constant(dst, NativeValue::boolean(in.b != 0)); break;
            case CCAMR_OP_MOVE: copy_slot(slots, dst, slots, lhs); break;
            case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL: case CCAMR_OP_DIV:
            case CCAMR_OP_IDIV: case CCAMR_OP_MOD: case CCAMR_OP_POW: case CCAMR_OP_UNM:
            case CCAMR_OP_BNOT: case CCAMR_OP_BAND: case CCAMR_OP_BOR: case CCAMR_OP_BXOR:
            case CCAMR_OP_SHL: case CCAMR_OP_SHR:
                arithmetic(in.op, dst, lhs, rhs);
                break;
            case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
            case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
                compare(in.op, dst, lhs, rhs);
                break;
            case CCAMR_OP_NOT: emit_not(dst, lhs); break;
            case CCAMR_OP_JMP: jump(labels[in.a]); break;
            case CCAMR_OP_BRANCH: truthy(dst, labels[in.b], labels[in.c]); break;
            case CCAMR_OP_CLOSURE: store_constant(dst, NativeValue::closure(in.b)); break;
            case CCAMR_OP_CALL: case CCAMR_OP_TAILCALL: emit_call(in); break;
            case CCAMR_OP_RETURN: emit_return(in); break;
            case CCAMR_OP_ERROR:
                move(arg(0), ctx);
                address_of(arg(1), slots, dst);
                load(tmp0, ctx, offsetof(ScalarContext, error));
                call(tmp0);
                immediate(arg(0), static_cast<unsigned>(NativeStatus::raised));
                jump(exit);
                break;
            default: return false;
            }
        }
        epilogue();
        if (!this->resolve()) return false;
        result.name = proto.name;
        result.num_slots = proto.num_slots;
        result.num_params = proto.num_params;
        result.code.reserve(this->words.size() * 4);
        for (std::uint32_t word : this->words)
            for (unsigned shift = 0; shift < 32; shift += 8)
                result.code.push_back(static_cast<std::uint8_t>(word >> shift));
        return true;
    }
};

} // namespace detail

/// Initialize a context for one invocation of a generated function (mapped or
/// linked). Keep `entries` alive through the call. `Limits::instructions`
/// counts each emitted bytecode instruction, including safepoints. The slot
/// budget is shared across calls and capped at 4096 slots; frame overhead
/// consumes 80 additional stack bytes per call, up to 256 concurrent frames.
inline NativeContext make_context(const NativeEntry* entries, std::uint32_t count,
                                  Limits limits = {}) {
    NativeContext context;
    context.scalar.functions = entries;
    context.scalar.function_count = count;
    context.scalar.step_limit = limits.instructions;
    context.scalar.arith = native_amd64::native_arith_impl;
    context.scalar.compare = native_amd64::native_compare_impl;
    context.scalar.error = native_amd64::native_error_impl;
    context.frames = std::min<std::uint64_t>(limits.nesting, detail::max_frames);
    context.slot_bytes_remaining =
        std::min<std::uint64_t>(limits.stack, detail::max_slots) * detail::slot_bytes;
    return context;
}

struct NativeImage {
    bool ok = false;
    std::string error;
    std::vector<NativeFunctionCode> functions;
    std::vector<std::uint8_t> text;
    std::uint32_t main = 0;
    unsigned physical_slots = 0;
};

/// Cross-emit on any supported LP64 build host. Preflight checks run before
/// lowering any code. No host instruction fetch or memory mapping is needed.
inline NativeImage emit(ISA target, const Program& program, Limits limits = {}) {
    NativeImage image;
    if (target != ISA::aarch64 && target != ISA::riscv64) {
        image.error = "unrecognized native ISA";
        return image;
    }
    try {
        verify(program, limits);
    } catch (const Error& error) {
        image.error = std::string("native subset rejected: ") + error.what();
        return image;
    }
    if (program.functions.size() > UINT32_MAX) {
        image.error = "too many native prototypes";
        return image;
    }
    unsigned physical_slots = 0;
    for (std::uint32_t i = 0; i < program.functions.size(); ++i) {
        const auto& proto = program.functions[i];
        if (!detail::validate_prototype(program, i, limits, image.error)) return image;
        if (proto.num_slots > detail::max_slots) {
            image.error = "native slot file exceeds 4096 slots";
            return image;
        }
        // The frontend records lexical `_ENV` even in functions with no
        // global references. GETUPVAL/SETUPVAL still fail preflight.
        if (std::any_of(proto.upvalues.begin(), proto.upvalues.end(),
                        [](const UpvalueDesc& up) { return up.name != "_ENV"; })) {
            image.error = "native closures cannot capture upvalues";
            return image;
        }
        if (proto.vararg && i != program.main) {
            image.error = "native closure prototypes cannot be variadic";
            return image;
        }
        for (const Instruction& in : proto.code) {
            // The general verifier checks reachable operands. The emitter also
            // sees unreachable instructions and must reject oversized ranges.
            if ((in.op == CCAMR_OP_CALL &&
                 (in.aux > proto.num_slots - in.b - 1 ||
                  (in.c != kOpen && in.c > proto.num_slots - in.a))) ||
                (in.op == CCAMR_OP_RETURN &&
                 (in.a >= proto.num_slots ||
                  (in.b != kOpen && in.b > proto.num_slots - in.a)))) {
                image.error = "native call or return operand range is out of bounds";
                return image;
            }
        }
        physical_slots = std::max(physical_slots, proto.num_slots);
    }

    NativeImage compiled;
    compiled.main = program.main;
    compiled.physical_slots = physical_slots;
    for (const auto& proto : program.functions) {
        NativeFunctionCode function;
        const bool lowered = target == ISA::aarch64
            ? detail::Lowering<detail::A64>(physical_slots).lower(proto, function)
            : detail::Lowering<detail::RV64>(physical_slots).lower(proto, function);
        if (!lowered) {
            image.error = "native branch displacement is outside the target range";
            return image;
        }
        function.entry_offset = compiled.text.size();
        compiled.text.insert(compiled.text.end(), function.code.begin(), function.code.end());
        compiled.functions.push_back(std::move(function));
    }
    compiled.ok = true;
    return compiled;
}

/// Host execution owns one RW-then-RX mapping. An invocation's scalar context
/// is local; immutable modules may be invoked from independent callers.
class NativeModule {
public:
    using Execution = native_amd64::NativeModule::Execution;

    static NativeModule compile(ISA target, const Program& program, Limits limits = {}) {
        NativeModule module;
        if (!host_supports_jit(target)) {
            module.image_.error = "native execution requires the matching little-endian Linux ABI";
            return module;
        }
        module.image_ = emit(target, program, limits);
        if (!module.image_.ok) return module;
#if CCAMR_NATIVE_RISC_HOST
        const auto size = module.image_.text.size();
        void* mapping = ::mmap(nullptr, size, PROT_READ | PROT_WRITE,
                               MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED) {
            module.image_.error = "native mmap RW failed";
            return module;
        }
        auto* begin = static_cast<char*>(mapping);
        module.mapping_ = Mapping(begin, Unmap{size});
        std::memcpy(mapping, module.image_.text.data(), size);
        if (::mprotect(mapping, size, PROT_READ | PROT_EXEC) != 0) {
            module.mapping_.reset();
            module.image_.error = "native mprotect RX failed";
            return module;
        }
        __builtin___clear_cache(begin, begin + size);
        for (const auto& function : module.image_.functions)
            module.entries_.push_back(reinterpret_cast<NativeEntry>(begin + function.entry_offset));
#endif
        return module;
    }

    bool supported() const noexcept { return mapping_ != nullptr; }
    const std::string& error() const noexcept { return image_.error; }
    const std::vector<NativeFunctionCode>& functions() const noexcept { return image_.functions; }
    const std::vector<std::uint8_t>& image() const noexcept { return image_.text; }

#if defined(__clang__)
    __attribute__((no_sanitize("function")))
#endif
    Execution execute(const std::vector<Value>& args, Limits limits = {}) const {
        Execution result;
        if (!supported()) {
            result.error = error().empty() ? "native module is not compiled" : error();
            return result;
        }
        if (args.size() > UINT32_MAX) {
            result.error = "too many native entry arguments";
            return result;
        }
        const unsigned capacity = image_.physical_slots;
        if (capacity > limits.stack) {
            result.status = NativeStatus::limit;
            result.error = "native frame exceeds execution stack limit";
            return result;
        }
        std::vector<NativeValue> native_args;
        native_args.reserve(args.size());
        for (const Value& arg : args) {
            NativeValue value;
            if (!native_amd64::to_native_value(arg, value)) {
                result.error = "native entry arguments must be nil, boolean or number";
                return result;
            }
            native_args.push_back(value);
        }
        std::vector<NativeValue> out(capacity);
        std::uint32_t count = 0;
        auto context = make_context(entries_.data(), static_cast<std::uint32_t>(entries_.size()), limits);
        const std::int32_t status = entries_[image_.main](
            &context.scalar, native_args.data(), static_cast<std::uint32_t>(native_args.size()),
            out.data(), capacity, &count);
        result.steps = context.scalar.steps;
        result.status = static_cast<NativeStatus>(status != 0 ? status : context.scalar.status);
        if (result.status != NativeStatus::ok) {
            result.error = context.scalar.message[0] != '\0'
                ? context.scalar.message : native_amd64::to_string(result.status);
            return result;
        }
        if (count > capacity) {
            result.status = NativeStatus::limit;
            result.error = "native results exceed frame capacity";
            return result;
        }
        for (unsigned i = 0; i < count; ++i) {
            if (out[i].tag == static_cast<unsigned>(NativeTag::closure)) {
                result.status = NativeStatus::unsupported;
                result.error = "native result closure cannot cross the Value boundary";
                result.results.clear();
                return result;
            }
            result.results.push_back(native_amd64::from_native_value(out[i]));
        }
        result.ok = true;
        return result;
    }

private:
    struct Unmap {
        std::size_t size;
        void operator()(char* ptr) const noexcept {
#if CCAMR_NATIVE_RISC_HOST
            ::munmap(ptr, size);
#else
            (void)ptr;
            (void)size;
#endif
        }
    };
    using Mapping = std::unique_ptr<char, Unmap>;
    Mapping mapping_{nullptr, Unmap{0}};
    NativeImage image_;
    std::vector<NativeEntry> entries_;
};

struct ObjectImage {
    bool ok = false;
    std::string error;
    std::vector<std::uint8_t> elf;
};

/// Deterministic ELF64 ET_REL: `.text`, `.symtab`, `.strtab`, `.shstrtab`,
/// `.note.GNU-stack`. The exported `ccamr_native_entry` aliases the main
/// function; `ccamr_native_proto_N` names the entry for prototype N. The caller
/// supplies these function addresses and helpers via make_context. Local code
/// branches are already resolved; there are no external references/relocations.
inline ObjectImage emit_relocatable(ISA target, const Program& program, Limits limits = {}) {
    using native_amd64::native_object::detail::put16;
    using native_amd64::native_object::detail::put32;
    using native_amd64::native_object::detail::put64;
    using native_amd64::native_object::detail::pad_to;

    ObjectImage object;
    const NativeImage image = emit(target, program, limits);
    if (!image.ok) {
        object.error = image.error;
        return object;
    }

    std::vector<std::uint8_t> strings(1, 0), symbols(24, 0);
    auto symbol = [&](std::string_view name, std::uint8_t info, std::size_t value, std::size_t size) {
        put32(symbols, static_cast<std::uint32_t>(strings.size()));
        strings.insert(strings.end(), name.begin(), name.end());
        strings.push_back(0);
        symbols.push_back(info);
        symbols.push_back(0);             // st_other
        put16(symbols, 1);                 // st_shndx: .text
        put64(symbols, value);
        put64(symbols, size);
    };
    const bool a64 = target == ISA::aarch64;
    if (a64) symbol("$x", 0x00, 0, 0);    // STB_LOCAL | STT_NOTYPE; A64 code mapping
    const auto& entry = image.functions[image.main];
    symbol("ccamr_native_entry", 0x12, entry.entry_offset, entry.code.size());
    for (std::size_t i = 0; i < image.functions.size(); ++i) {
        const auto& function = image.functions[i];
        symbol("ccamr_native_proto_" + std::to_string(i), 0x12, function.entry_offset,
               function.code.size());
    }

    struct Section {
        std::string_view name;
        std::uint32_t type, link, info;
        std::uint64_t flags, alignment, entry_size;
        const std::vector<std::uint8_t>* data;
    };
    std::vector<std::uint8_t> names(1, 0), empty, section_headers(64, 0);
    const Section sections[] = {
        {".text", 1, 0, 0, 6, 4, 0, &image.text},
        {".symtab", 2, 3, a64 ? 2u : 1u, 0, 8, 24, &symbols},
        {".strtab", 3, 0, 0, 0, 1, 0, &strings},
        {".note.GNU-stack", 1, 0, 0, 0, 1, 0, &empty},
        {".shstrtab", 3, 0, 0, 0, 1, 0, &names},
    };
    for (const Section& section : sections) {
        names.insert(names.end(), section.name.begin(), section.name.end());
        names.push_back(0);
    }
    // Reserve the header until all section offsets are known.
    auto& elf = object.elf;
    elf.resize(64, 0);
    std::uint32_t name_offset = 1;
    for (const Section& section : sections) {
        pad_to(elf, section.alignment);
        put32(section_headers, name_offset);
        put32(section_headers, section.type);
        put64(section_headers, section.flags);
        put64(section_headers, 0); // sh_addr
        put64(section_headers, elf.size());
        put64(section_headers, section.data->size());
        put32(section_headers, section.link);
        put32(section_headers, section.info);
        put64(section_headers, section.alignment);
        put64(section_headers, section.entry_size);
        elf.insert(elf.end(), section.data->begin(), section.data->end());
        name_offset += static_cast<std::uint32_t>(section.name.size() + 1);
    }
    pad_to(elf, 8);
    std::vector<std::uint8_t> header = {0x7f, 'E', 'L', 'F', 2, 1, 1, 0};
    header.resize(16, 0);
    put16(header, 1);                    // ET_REL
    put16(header, a64 ? 183 : 243);      // EM_AARCH64 / EM_RISCV
    put32(header, 1);                    // EV_CURRENT
    put64(header, 0);                    // e_entry
    put64(header, 0);                    // e_phoff
    put64(header, elf.size());           // e_shoff
    put32(header, a64 ? 0u : 4u);        // EF_RISCV_FLOAT_ABI_DOUBLE
    put16(header, 64);                   // e_ehsize
    put16(header, 0);                    // e_phentsize
    put16(header, 0);                    // e_phnum
    put16(header, 64);                   // e_shentsize
    put16(header, 6);                    // e_shnum
    put16(header, 5);                    // e_shstrndx
    std::copy(header.begin(), header.end(), elf.begin());
    elf.insert(elf.end(), section_headers.begin(), section_headers.end());
    object.ok = true;
    return object;
}

} // namespace ccamr::native_risc

#undef CCAMR_NATIVE_RISC_HOST
