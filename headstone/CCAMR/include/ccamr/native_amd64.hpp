#pragma once
/// @file native_amd64.hpp
/// @implstring In-process amd64 native backend for a deliberately bounded,
/// verified bytecode subset. It lowers `Program` instructions to real x86-64
/// machine bytes (REX/ModRM/SIB, integer ALU, SSE2 scalar double), places them
/// in a W^X mapping, and executes them through a documented C ABI shim.
/// Supported: nil/boolean/integer/float constants and registers, MOVE,
/// integer and float ADD/SUB/MUL/DIV/IDIV/MOD/POW (fast paths for the common
/// cases, shared semantic helper for mixed/error cases), UNM and bitwise
/// operations, numeric comparisons, NOT/JMP/BRANCH, CLOSURE of a prototype
/// without upvalues, CALL through the context function table, fixed/open
/// RETURN, SAFEPOINT/step limits and ERROR exits. Everything else is refused
/// at compile time; there is no silent approximation and no compiler/linker
/// process. The emitter is enabled only on Linux x86-64; on other hosts the
/// same API compiles but reports unavailable and refuses execution.
#include "bytecode.hpp"
#include "diagnostic.hpp"
#include "value.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(__linux__) && (defined(__x86_64__) || defined(__amd64__))
#define CCAMR_NATIVE_AMD64_HOST 1
#include <sys/mman.h>
#include <unistd.h>
#else
#define CCAMR_NATIVE_AMD64_HOST 0
#endif

namespace ccamr {
namespace native_amd64 {

/// Runtime tag for a value in the native register file. The 16-byte layout is
/// part of the documented C ABI: `tag` at offset 0, `aux` at 4, `bits` at 8.
enum class NativeTag : std::uint32_t {
    nil = 0,
    boolean = 1,
    integer = 2,
    floating = 3,
    closure = 4,
};

inline const char* to_string(NativeTag tag) noexcept {
    switch (tag) {
    case NativeTag::nil: return "nil";
    case NativeTag::boolean: return "boolean";
    case NativeTag::integer: return "integer";
    case NativeTag::floating: return "floating";
    case NativeTag::closure: return "closure";
    }
    return "unknown";
}

struct NativeValue {
    std::uint32_t tag = 0;
    std::uint32_t aux = 0;
    std::uint64_t bits = 0;

    static NativeValue nil() noexcept { return NativeValue{}; }
    static NativeValue boolean(bool v) noexcept {
        NativeValue out;
        out.tag = static_cast<std::uint32_t>(NativeTag::boolean);
        out.bits = v ? 1u : 0u;
        return out;
    }
    static NativeValue integer(std::int64_t v) noexcept {
        NativeValue out;
        out.tag = static_cast<std::uint32_t>(NativeTag::integer);
        out.bits = static_cast<std::uint64_t>(v);
        return out;
    }
    static NativeValue floating(double v) noexcept {
        NativeValue out;
        out.tag = static_cast<std::uint32_t>(NativeTag::floating);
        std::memcpy(&out.bits, &v, sizeof v);
        return out;
    }
    static NativeValue closure(std::uint32_t prototype) noexcept {
        NativeValue out;
        out.tag = static_cast<std::uint32_t>(NativeTag::closure);
        out.bits = prototype;
        return out;
    }

    bool truthy() const noexcept {
        if (tag == static_cast<std::uint32_t>(NativeTag::nil)) return false;
        if (tag == static_cast<std::uint32_t>(NativeTag::boolean)) return bits != 0;
        return true;
    }
    std::int64_t as_integer() const noexcept { return static_cast<std::int64_t>(bits); }
    double as_floating() const noexcept {
        double out = 0.0;
        std::memcpy(&out, &bits, sizeof out);
        return out;
    }
};

static_assert(sizeof(NativeValue) == 16, "native value ABI is two 64-bit words");
static_assert(offsetof(NativeValue, tag) == 0, "native value tag offset");
static_assert(offsetof(NativeValue, bits) == 8, "native value payload offset");

/// Convert a reference `Value` into the native subset. Strings, tables and
/// functions are outside the subset and return false.
inline bool to_native_value(const Value& value, NativeValue& out) noexcept {
    if (value.is_nil()) { out = NativeValue::nil(); return true; }
    if (const bool* b = value.as_boolean()) { out = NativeValue::boolean(*b); return true; }
    if (const std::int64_t* i = value.as_integer()) {
        out = NativeValue::integer(*i);
        return true;
    }
    if (const double* f = value.as_float()) { out = NativeValue::floating(*f); return true; }
    return false;
}

inline Value from_native_value(const NativeValue& value) {
    switch (static_cast<NativeTag>(value.tag)) {
    case NativeTag::nil: return Value();
    case NativeTag::boolean: return Value(value.bits != 0);
    case NativeTag::integer: return Value(value.as_integer());
    case NativeTag::floating: return Value(value.as_floating());
    case NativeTag::closure: return Value();
    }
    return Value();
}

enum class NativeStatus : std::int32_t {
    ok = 0,
    unsupported = 1,
    type_error = 2,
    arithmetic_error = 3,
    limit = 4,
    raised = 5,
    call_error = 6,
    internal_error = 7,
};

/// Arithmetic opcode order used by the C ABI shim; numerically identical to
/// `ccamr::ArithOp` so the helper can dispatch without a second table.
enum class NativeArith : std::uint32_t {
    unm = 0, add, sub, mul, div, idiv, mod, pow,
    bnot, band, bor, bxor, shl, shr,
};

/// Comparison opcode order used by the C ABI shim.
enum class NativeCompare : std::uint32_t { eq = 0, ne, lt, le, gt, ge };

inline const char* to_string(NativeStatus status) noexcept {
    switch (status) {
    case NativeStatus::ok: return "ok";
    case NativeStatus::unsupported: return "unsupported";
    case NativeStatus::type_error: return "type_error";
    case NativeStatus::arithmetic_error: return "arithmetic_error";
    case NativeStatus::limit: return "limit";
    case NativeStatus::raised: return "raised";
    case NativeStatus::call_error: return "call_error";
    case NativeStatus::internal_error: return "internal_error";
    }
    return "internal_error";
}

struct NativeContext;

/// C ABI of one compiled prototype. `args` is the caller's argument array,
/// `out` the caller-owned result array, `out_capacity` its element count.
using NativeEntry = std::int32_t (*)(NativeContext*, const NativeValue*,
                                     std::uint32_t, NativeValue*, std::uint32_t,
                                     std::uint32_t*);

/// Shared semantic helpers. Generated code calls these only when a fast path
/// cannot apply (mixed int/float, non-numeric operands, numeric edge cases).
using NativeArithFn = std::int32_t (*)(NativeContext*, NativeValue*,
                                       const NativeValue*, const NativeValue*,
                                       std::uint32_t);
using NativeCompareFn = std::int32_t (*)(NativeContext*, NativeValue*,
                                         const NativeValue*, const NativeValue*,
                                         std::uint32_t);
using NativeErrorFn = void (*)(NativeContext*, const NativeValue*);

/// Calling context and documented C ABI shim. Generated functions receive a
/// pointer to this object in `rdi`, call the `functions` table for bytecode
/// CALL, and use `arith`/`compare`/`error` for shared semantics. `status` and
/// `message` are observable after a non-zero return.
struct NativeContext {
    const NativeEntry* functions = nullptr;
    std::uint32_t function_count = 0;
    std::uint64_t steps = 0;
    std::uint64_t step_limit = ~std::uint64_t{0};
    NativeArithFn arith = nullptr;
    NativeCompareFn compare = nullptr;
    NativeErrorFn error = nullptr;
    std::int32_t status = 0;
    std::uint32_t reserved = 0;
    char message[160] = {};

    void fail(NativeStatus code, const char* text) noexcept {
        status = static_cast<std::int32_t>(code);
        std::snprintf(message, sizeof message, "%s", text != nullptr ? text : "");
    }
    void fail_owned(NativeStatus code, const std::string& text) noexcept {
        status = static_cast<std::int32_t>(code);
        std::snprintf(message, sizeof message, "%s", text.c_str());
    }
};

static_assert(offsetof(NativeContext, functions) == 0, "context ABI: functions");
static_assert(offsetof(NativeContext, function_count) == 8, "context ABI: count");
static_assert(offsetof(NativeContext, steps) == 16, "context ABI: steps");
static_assert(offsetof(NativeContext, step_limit) == 24, "context ABI: step_limit");
static_assert(offsetof(NativeContext, arith) == 32, "context ABI: arith");
static_assert(offsetof(NativeContext, compare) == 40, "context ABI: compare");
static_assert(offsetof(NativeContext, error) == 48, "context ABI: error");
static_assert(offsetof(NativeContext, status) == 56, "context ABI: status");
static_assert(offsetof(NativeContext, message) == 64, "context ABI: message");

inline std::int32_t native_arith_impl(NativeContext* ctx, NativeValue* out,
                                      const NativeValue* a, const NativeValue* b,
                                      std::uint32_t op) {
    if (a->tag == static_cast<std::uint32_t>(NativeTag::closure) ||
        b->tag == static_cast<std::uint32_t>(NativeTag::closure)) {
        ctx->fail(NativeStatus::type_error,
                  "closure values are outside the native arithmetic subset");
        return static_cast<std::int32_t>(NativeStatus::type_error);
    }
    try {
        const Value va = from_native_value(*a);
        const Value vb = from_native_value(*b);
        const Value result = ccamr::arith(static_cast<ArithOp>(op), va, vb, Span{});
        if (!to_native_value(result, *out)) {
            ctx->fail(NativeStatus::type_error, "native arithmetic result outside subset");
            return static_cast<std::int32_t>(NativeStatus::type_error);
        }
        ctx->status = 0;
        return 0;
    } catch (const Error& error) {
        ctx->fail_owned(NativeStatus::arithmetic_error, error.what());
        return static_cast<std::int32_t>(NativeStatus::arithmetic_error);
    } catch (...) {
        ctx->fail(NativeStatus::internal_error, "native arithmetic helper failed");
        return static_cast<std::int32_t>(NativeStatus::internal_error);
    }
}

inline std::int32_t native_compare_impl(NativeContext* ctx, NativeValue* out,
                                        const NativeValue* a, const NativeValue* b,
                                        std::uint32_t op) {
    if (a->tag == static_cast<std::uint32_t>(NativeTag::closure) ||
        b->tag == static_cast<std::uint32_t>(NativeTag::closure)) {
        ctx->fail(NativeStatus::type_error,
                  "closure values are outside the native comparison subset");
        return static_cast<std::int32_t>(NativeStatus::type_error);
    }
    try {
        const Value va = from_native_value(*a);
        const Value vb = from_native_value(*b);
        bool result = false;
        switch (static_cast<NativeCompare>(op)) {
        case NativeCompare::eq: result = raw_equal(va, vb); break;
        case NativeCompare::ne: result = !raw_equal(va, vb); break;
        case NativeCompare::lt: result = value_less(va, vb); break;
        case NativeCompare::le: result = value_less_equal(va, vb); break;
        case NativeCompare::gt: result = value_less(vb, va); break;
        case NativeCompare::ge: result = value_less_equal(vb, va); break;
        }
        *out = NativeValue::boolean(result);
        ctx->status = 0;
        return 0;
    } catch (const Error& error) {
        ctx->fail_owned(NativeStatus::type_error, error.what());
        return static_cast<std::int32_t>(NativeStatus::type_error);
    } catch (...) {
        ctx->fail(NativeStatus::internal_error, "native comparison helper failed");
        return static_cast<std::int32_t>(NativeStatus::internal_error);
    }
}

inline void native_error_impl(NativeContext* ctx, const NativeValue* value) {
    const NativeTag tag = value == nullptr ? NativeTag::nil
                                           : static_cast<NativeTag>(value->tag);
    if (value != nullptr && tag == NativeTag::integer) {
        std::snprintf(ctx->message, sizeof ctx->message, "%lld",
                      static_cast<long long>(value->as_integer()));
    } else if (value != nullptr && tag == NativeTag::floating) {
        std::snprintf(ctx->message, sizeof ctx->message, "%.14g", value->as_floating());
    } else {
        std::snprintf(ctx->message, sizeof ctx->message, "native error on a %s value",
                      to_string(tag));
    }
    ctx->status = static_cast<std::int32_t>(NativeStatus::raised);
}

namespace detail {

// System V AMD64 register numbers. Only a fixed scratch set is used: rax/rcx/
// rdx/rsi/rdi/r8-r11 for instruction-local values, rbx/r12-r15 for the context,
// result pointers, frame base and output capacity. R14 always points at virtual
// slot 0; every operand is addressed as [r14+disp32] (REX.W + ModRM mod=10,
// rm=100 + SIB base=110), which is why no caller-provided slot pointer is
// trusted after the prologue.
constexpr int RAX = 0, RCX = 1, RDX = 2, RBX = 3, RSP = 4;
constexpr int RSI = 6, RDI = 7, R8 = 8, R9 = 9, R10 = 10, R11 = 11;
constexpr int R12 = 12, R13 = 13, R14 = 14, R15 = 15;
constexpr int XMM0 = 0, XMM1 = 1;

inline std::int32_t i32(std::uint32_t v) noexcept { return static_cast<std::int32_t>(v); }

struct CodeBuffer {
    std::vector<std::uint8_t> bytes;
    std::vector<std::int64_t> labels;
    std::vector<std::pair<std::size_t, std::size_t>> fixups;

    int new_label() {
        labels.push_back(-1);
        return static_cast<int>(labels.size()) - 1;
    }
    void bind(int label) { labels[static_cast<std::size_t>(label)] = static_cast<std::int64_t>(bytes.size()); }
    void u8(std::uint8_t b) { bytes.push_back(b); }
    void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
    void rex(bool w, int reg, int index, int rm) {
        std::uint8_t rex = 0x40;
        if (w) rex = static_cast<std::uint8_t>(rex | 0x08);
        if ((reg & 8) != 0) rex = static_cast<std::uint8_t>(rex | 0x04);
        if ((index & 8) != 0) rex = static_cast<std::uint8_t>(rex | 0x02);
        if ((rm & 8) != 0) rex = static_cast<std::uint8_t>(rex | 0x01);
        if (rex != 0x40) u8(rex);
    }
    void modrm(int mod, int reg, int rm) {
        u8(static_cast<std::uint8_t>(((mod & 3) << 6) | ((reg & 7) << 3) | (rm & 7)));
    }
    /// [base + disp32], using SIB unconditionally so r14/rsp work the same way.
    void mem_operand(int reg, int base, std::int32_t disp) {
        modrm(2, reg, 4);
        u8(static_cast<std::uint8_t>((4 << 3) | (base & 7)));  // scale=0, index=none
        u32(static_cast<std::uint32_t>(disp));
    }
    void mov_rm64(int dst, int base, std::int32_t disp) {
        rex(true, dst, 0, base);
        u8(0x8b);
        mem_operand(dst, base, disp);
    }
    void mov_mr64(int base, std::int32_t disp, int src) {
        rex(true, src, 0, base);
        u8(0x89);
        mem_operand(src, base, disp);
    }
    void mov_rm32(int dst, int base, std::int32_t disp) {
        rex(false, dst, 0, base);
        u8(0x8b);
        mem_operand(dst, base, disp);
    }
    void mov_mr32(int base, std::int32_t disp, int src) {
        rex(false, src, 0, base);
        u8(0x89);
        mem_operand(src, base, disp);
    }
    void mov_mr32_imm(int base, std::int32_t disp, std::uint32_t imm) {
        rex(false, 0, 0, base);
        u8(0xc7);
        mem_operand(0, base, disp);
        u32(imm);
    }
    void lea(int dst, int base, std::int32_t disp) {
        rex(true, dst, 0, base);
        u8(0x8d);
        mem_operand(dst, base, disp);
    }
    void lea_sib(int dst, int base, int index) {
        rex(true, dst, index, base);
        u8(0x8d);
        modrm(0, dst, 4);
        u8(static_cast<std::uint8_t>(((index & 7) << 3) | (base & 7)));
    }
    void mov_rr64(int dst, int src) {
        rex(true, src, 0, dst);
        u8(0x89);
        modrm(3, src, dst);
    }
    void mov_rr32(int dst, int src) {
        rex(false, src, 0, dst);
        u8(0x89);
        modrm(3, src, dst);
    }
    void mov_ri64(int dst, std::uint64_t imm) {
        rex(true, 0, 0, dst);
        u8(static_cast<std::uint8_t>(0xb8 + (dst & 7)));
        u64(imm);
    }
    void mov_ri32(int dst, std::uint32_t imm) {
        rex(false, 0, 0, dst);
        u8(static_cast<std::uint8_t>(0xb8 + (dst & 7)));
        u32(imm);
    }
    void alu_rm64(std::uint8_t opcode, int dst, int base, std::int32_t disp) {
        rex(true, dst, 0, base);
        u8(opcode);
        mem_operand(dst, base, disp);
    }
    void alu_rr64(std::uint8_t opcode, int dst, int src) {
        rex(true, src, 0, dst);
        u8(opcode);
        modrm(3, src, dst);
    }
    void imul_rr64(int dst, int src) {
        rex(true, dst, 0, src);
        u8(0x0f);
        u8(0xaf);
        modrm(3, dst, src);
    }
    void neg64(int reg) {
        rex(true, 0, 0, reg);
        u8(0xf7);
        modrm(3, 3, reg);
    }
    void movzx8_32(int dst, int src) {
        rex(false, dst, 0, src);
        u8(0x0f);
        u8(0xb6);
        modrm(3, dst, src);
    }
    void setcc(std::uint8_t cc, int reg) {
        rex(false, 0, 0, reg);
        u8(0x0f);
        u8(static_cast<std::uint8_t>(0x90 + cc));
        modrm(3, 0, reg);
    }
    void cmp_rr64(int a, int b) { alu_rr64(0x39, a, b); }  // cmp a,b
    void cmp_ri32(int reg, std::uint32_t imm) {
        rex(false, 0, 0, reg);
        u8(0x81);
        modrm(3, 7, reg);
        u32(imm);
    }
    void inc_mem64(int base, std::int32_t disp) {
        rex(true, 0, 0, base);
        u8(0xff);
        mem_operand(0, base, disp);
    }
    void push(int reg) {
        if (reg >= 8) u8(0x41);
        u8(static_cast<std::uint8_t>(0x50 + (reg & 7)));
    }
    void pop(int reg) {
        if (reg >= 8) u8(0x41);
        u8(static_cast<std::uint8_t>(0x58 + (reg & 7)));
    }
    void ret() { u8(0xc3); }
    void jmp_label(int label) {
        u8(0xe9);
        fixups.emplace_back(bytes.size(), static_cast<std::size_t>(label));
        u32(0);
    }
    void jcc_label(std::uint8_t cc, int label) {
        u8(0x0f);
        u8(static_cast<std::uint8_t>(0x80 + cc));
        fixups.emplace_back(bytes.size(), static_cast<std::size_t>(label));
        u32(0);
    }
    void call_rax() { u8(0xff); modrm(3, 2, RAX); }
    void call_rm64(int base, std::int32_t disp) {
        rex(false, 0, 0, base);
        u8(0xff);
        mem_operand(2, base, disp);
    }
    void sub_rsp(std::uint32_t n) {
        rex(true, 0, 0, RSP); u8(0x81); modrm(3, 5, RSP); u32(n);
    }
    void add_rsp(std::uint32_t n) {
        rex(true, 0, 0, RSP); u8(0x81); modrm(3, 0, RSP); u32(n);
    }
    void rep_stosq() { u8(0xf3); u8(0x48); u8(0xab); }
    void shl_ri64(int reg, std::uint8_t count) {
        rex(true, 0, 0, reg); u8(0xc1); modrm(3, 4, reg); u8(count);
    }
    void sse_mem(std::uint8_t prefix, std::uint8_t opcode, int xmm, int base, std::int32_t disp) {
        u8(prefix);
        rex(false, xmm, 0, base);
        u8(0x0f);
        u8(opcode);
        mem_operand(xmm, base, disp);
    }
    void sse_rr(std::uint8_t prefix, std::uint8_t opcode, int dst, int src) {
        u8(prefix);
        rex(false, dst, 0, src);
        u8(0x0f);
        u8(opcode);
        modrm(3, dst, src);
    }
    void movsd_load(int xmm, int base, std::int32_t disp) { sse_mem(0xf2, 0x10, xmm, base, disp); }
    void movsd_store(int base, std::int32_t disp, int xmm) {
        u8(0xf2); rex(false, xmm, 0, base); u8(0x0f); u8(0x11);
        mem_operand(xmm, base, disp);
    }
    void addsd(int dst, int src) { sse_rr(0xf2, 0x58, dst, src); }
    void subsd(int dst, int src) { sse_rr(0xf2, 0x5c, dst, src); }
    void mulsd(int dst, int src) { sse_rr(0xf2, 0x59, dst, src); }
    void divsd(int dst, int src) { sse_rr(0xf2, 0x5e, dst, src); }
    void ucomisd(int a, int b) { u8(0x66); rex(false, a, 0, b); u8(0x0f); u8(0x2e); modrm(3, a, b); }

    void cmp_rr32(int a, int b) { rex(false, b, 0, a); u8(0x39); modrm(3, b, a); }
    void call_reg(int reg) { rex(false, 0, 0, reg); u8(0xff); modrm(3, 2, reg); }
    void mov_rm64_sib(int dst, int base, int index, int scale) {
        rex(true, dst, index, base);
        u8(0x8b);
        modrm(0, dst, 4);
        u8(static_cast<std::uint8_t>(((scale & 3) << 6) | ((index & 7) << 3) | (base & 7)));
    }
    void add_ri8(int reg, std::uint8_t imm) {
        rex(true, 0, 0, reg); u8(0x83); modrm(3, 0, reg); u8(imm);
    }
    void dec32(int reg) {
        rex(false, 0, 0, reg); u8(0xff); modrm(3, 1, reg);
    }
    void test32(int a, int b) {
        rex(false, b, 0, a); u8(0x85); modrm(3, b, a);
    }
    void xor32(int a, int b) {
        rex(false, b, 0, a); u8(0x31); modrm(3, b, a);
    }

    void resolve() {
        for (const auto& fix : fixups) {
            const std::int64_t target = labels[fix.second];
            const std::int64_t rel = target - static_cast<std::int64_t>(fix.first + 4);
            for (int i = 0; i < 4; ++i)
                bytes[fix.first + static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(static_cast<std::uint64_t>(rel) >> (8 * i));
        }
    }
};

}  // namespace detail

struct NativeFunctionCode {
    std::string name;
    std::vector<std::uint8_t> code;
    std::size_t entry_offset = 0;
    std::uint32_t num_slots = 0;
    std::uint32_t num_params = 0;
};

namespace detail {

inline bool constant_supported(const Value& value) noexcept {
    return value.is_nil() || value.is_boolean() || value.is_integer() || value.is_float();
}

inline bool opcode_supported(ccamr_opcode op) noexcept {
    switch (op) {
    case CCAMR_OP_NOP:
    case CCAMR_OP_LOADK:
    case CCAMR_OP_LOADNIL:
    case CCAMR_OP_LOADBOOL:
    case CCAMR_OP_MOVE:
    case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL: case CCAMR_OP_DIV:
    case CCAMR_OP_IDIV: case CCAMR_OP_MOD: case CCAMR_OP_POW:
    case CCAMR_OP_UNM: case CCAMR_OP_BNOT:
    case CCAMR_OP_BAND: case CCAMR_OP_BOR: case CCAMR_OP_BXOR:
    case CCAMR_OP_SHL: case CCAMR_OP_SHR:
    case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
    case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
    case CCAMR_OP_NOT:
    case CCAMR_OP_JMP: case CCAMR_OP_BRANCH: case CCAMR_OP_RETURN:
    case CCAMR_OP_CLOSURE: case CCAMR_OP_CALL: case CCAMR_OP_TAILCALL:
    case CCAMR_OP_SAFEPOINT: case CCAMR_OP_ERROR:
        return true;
    default:
        return false;
    }
}

inline std::string opcode_name(ccamr_opcode op) {
    switch (op) {
    case CCAMR_OP_NOP: return "NOP";
    case CCAMR_OP_LOADK: return "LOADK";
    case CCAMR_OP_LOADNIL: return "LOADNIL";
    case CCAMR_OP_LOADBOOL: return "LOADBOOL";
    case CCAMR_OP_MOVE: return "MOVE";
    case CCAMR_OP_ADD: return "ADD"; case CCAMR_OP_SUB: return "SUB";
    case CCAMR_OP_MUL: return "MUL"; case CCAMR_OP_DIV: return "DIV";
    case CCAMR_OP_IDIV: return "IDIV"; case CCAMR_OP_MOD: return "MOD";
    case CCAMR_OP_POW: return "POW"; case CCAMR_OP_UNM: return "UNM";
    case CCAMR_OP_BNOT: return "BNOT"; case CCAMR_OP_BAND: return "BAND";
    case CCAMR_OP_BOR: return "BOR"; case CCAMR_OP_BXOR: return "BXOR";
    case CCAMR_OP_SHL: return "SHL"; case CCAMR_OP_SHR: return "SHR";
    case CCAMR_OP_EQ: return "EQ"; case CCAMR_OP_NE: return "NE";
    case CCAMR_OP_LT: return "LT"; case CCAMR_OP_LE: return "LE";
    case CCAMR_OP_GT: return "GT"; case CCAMR_OP_GE: return "GE";
    case CCAMR_OP_NOT: return "NOT"; case CCAMR_OP_JMP: return "JMP";
    case CCAMR_OP_BRANCH: return "BRANCH"; case CCAMR_OP_RETURN: return "RETURN";
    case CCAMR_OP_CLOSURE: return "CLOSURE"; case CCAMR_OP_CALL: return "CALL";
    case CCAMR_OP_SAFEPOINT: return "SAFEPOINT"; case CCAMR_OP_ERROR: return "ERROR";
    case CCAMR_OP_FORPREP: return "FORPREP"; case CCAMR_OP_FORLOOP: return "FORLOOP";
    default: return "opcode " + std::to_string(static_cast<int>(op));
    }
}

inline bool validate_prototype(const Program& program, std::uint32_t index,
                               const Limits& limits, std::string& error) {
    const Prototype& proto = program.functions[index];
    if (proto.num_slots == 0 || proto.num_slots > limits.locals ||
        proto.num_slots > limits.stack) {
        error = "prototype '" + proto.name + "': slot file exceeds Limits";
        return false;
    }
    if (proto.code.size() > limits.instructions) {
        error = "prototype '" + proto.name + "': instruction count exceeds Limits";
        return false;
    }
    for (const Value& constant : proto.constants) {
        if (!constant_supported(constant)) {
            error = "prototype '" + proto.name + "': non-numeric constant is outside the native subset";
            return false;
        }
    }
    for (const Instruction& in : proto.code) {
        if (!opcode_supported(in.op)) {
            error = "prototype '" + proto.name + "': " + opcode_name(in.op) +
                    " is outside the native subset";
            return false;
        }
        const std::uint32_t slots = proto.num_slots;
        switch (in.op) {
        case CCAMR_OP_LOADK:
            if (in.a >= slots || in.b >= proto.constants.size()) {
                error = "prototype '" + proto.name + "': LOADK operand out of range";
                return false;
            }
            break;
        case CCAMR_OP_LOADNIL:
        case CCAMR_OP_LOADBOOL:
        case CCAMR_OP_UNM:
        case CCAMR_OP_BNOT:
        case CCAMR_OP_NOT:
            if (in.a >= slots || (in.op != CCAMR_OP_LOADNIL && in.op != CCAMR_OP_LOADBOOL && in.b >= slots)) {
                error = "prototype '" + proto.name + "': unary operand out of range";
                return false;
            }
            break;
        case CCAMR_OP_MOVE:
            if (in.a >= slots || in.b >= slots) {
                error = "prototype '" + proto.name + "': MOVE operand out of range";
                return false;
            }
            break;
        case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL: case CCAMR_OP_DIV:
        case CCAMR_OP_IDIV: case CCAMR_OP_MOD: case CCAMR_OP_POW:
        case CCAMR_OP_BAND: case CCAMR_OP_BOR: case CCAMR_OP_BXOR:
        case CCAMR_OP_SHL: case CCAMR_OP_SHR:
        case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
        case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
            if (in.a >= slots || in.b >= slots || in.c >= slots) {
                error = "prototype '" + proto.name + "': binary operand out of range";
                return false;
            }
            break;
        case CCAMR_OP_CLOSURE:
            if (in.a >= slots || in.b >= program.functions.size()) {
                error = "prototype '" + proto.name + "': CLOSURE target out of range";
                return false;
            }
            break;
        case CCAMR_OP_CALL: case CCAMR_OP_TAILCALL:
            if (in.a >= slots || in.b >= slots || in.aux == kOpen ||
                in.b + 1 + in.aux > slots) {
                error = "prototype '" + proto.name + "': CALL argument list is outside the native subset";
                return false;
            }
            break;
        case CCAMR_OP_RETURN:
            if (in.b != kOpen && (in.a >= slots || in.a + in.b > slots)) {
                error = "prototype '" + proto.name + "': RETURN range out of bounds";
                return false;
            }
            break;
        case CCAMR_OP_JMP:
            if (in.b != 0 || in.a >= proto.code.size()) {
                error = "prototype '" + proto.name + "': goto metadata or JMP target is outside the native subset";
                return false;
            }
            break;
        case CCAMR_OP_BRANCH:
            if (in.a >= slots || in.b >= proto.code.size() || in.c >= proto.code.size()) {
                error = "prototype '" + proto.name + "': BRANCH target out of range";
                return false;
            }
            break;
        case CCAMR_OP_ERROR:
            if (in.a >= slots) {
                error = "prototype '" + proto.name + "': ERROR operand out of range";
                return false;
            }
            break;
        default:
            break;
        }
    }
    return true;
}

}  // namespace detail

/// Representative exact encodings emitted by this backend, for tests and
/// documentation. Displacements shown are the slot-1 address used by a
/// two-operand program (`slot * 16 == 0x10`).
struct NativeEncoding {
    const char* name;
    std::vector<std::uint8_t> bytes;
};

inline std::vector<NativeEncoding> encoding_examples() {
    return {
        {"mov rax,[r14+0x10]", {0x49, 0x8b, 0x84, 0x26, 0x10, 0x00, 0x00, 0x00}},
        {"add rax,[r14+0x10]", {0x49, 0x03, 0x84, 0x26, 0x10, 0x00, 0x00, 0x00}},
        {"sub rax,[r14+0x10]", {0x49, 0x2b, 0x84, 0x26, 0x10, 0x00, 0x00, 0x00}},
        {"imul rax,rcx", {0x48, 0x0f, 0xaf, 0xc1}},
        {"movsd xmm0,[r14+0x10]", {0xf2, 0x41, 0x0f, 0x10, 0x84, 0x26, 0x10, 0x00, 0x00, 0x00}},
        {"mulsd xmm0,xmm1", {0xf2, 0x0f, 0x59, 0xc1}},
        {"cmp rax,rcx", {0x48, 0x39, 0xc8}},
        {"setl al", {0x0f, 0x9c, 0xc0}},
        {"neg rax", {0x48, 0xf7, 0xd8}},
        {"call rax", {0xff, 0xd0}},
        {"ret", {0xc3}},
    };
}

/// Compiled native image. Move-only; owns the executable W^X mapping and the
/// documented context/function table. `compile` never returns partial code:
/// any unsupported prototype rejects the whole program.
class NativeModule {
public:
    struct Execution {
        bool ok = false;
        NativeStatus status = NativeStatus::unsupported;
        std::string error;
        std::vector<Value> results;
        std::uint64_t steps = 0;
    };

    NativeModule() = default;
    NativeModule(const NativeModule&) = delete;
    NativeModule& operator=(const NativeModule&) = delete;
    NativeModule(NativeModule&& other) noexcept { move_from(other); }
    NativeModule& operator=(NativeModule&& other) noexcept {
        if (this != &other) {
            release();
            move_from(other);
        }
        return *this;
    }
    ~NativeModule() { release(); }

    static NativeModule compile(const Program& program, Limits limits = {});

    bool supported() const noexcept { return supported_; }
    const std::string& error() const noexcept { return error_; }
    const std::vector<NativeFunctionCode>& functions() const noexcept { return functions_; }
    const std::vector<std::uint8_t>& image() const noexcept { return image_; }

    Execution execute(const std::vector<Value>& args, Limits limits = {});

private:
    void release() noexcept {
#if CCAMR_NATIVE_AMD64_HOST
        if (mapping_ != nullptr) {
            ::munmap(mapping_, mapping_size_);
        }
#endif
        mapping_ = nullptr;
        mapping_size_ = 0;
        entries_.clear();
        functions_.clear();
        image_.clear();
        supported_ = false;
    }
    void move_from(NativeModule& other) noexcept {
        supported_ = other.supported_;
        error_ = std::move(other.error_);
        functions_ = std::move(other.functions_);
        image_ = std::move(other.image_);
        entries_ = std::move(other.entries_);
        context_ = other.context_;
        mapping_ = other.mapping_;
        mapping_size_ = other.mapping_size_;
        main_ = other.main_;
        other.mapping_ = nullptr;
        other.mapping_size_ = 0;
        other.supported_ = false;
    }

    bool supported_ = false;
    std::string error_;
    std::vector<NativeFunctionCode> functions_;
    std::vector<std::uint8_t> image_;
    std::vector<NativeEntry> entries_;
    NativeContext context_{};
    void* mapping_ = nullptr;
    std::size_t mapping_size_ = 0;
    std::uint32_t main_ = 0;
};

namespace detail {

constexpr std::uint32_t TAG_NIL = static_cast<std::uint32_t>(NativeTag::nil);
constexpr std::uint32_t TAG_BOOL = static_cast<std::uint32_t>(NativeTag::boolean);
constexpr std::uint32_t TAG_INT = static_cast<std::uint32_t>(NativeTag::integer);
constexpr std::uint32_t TAG_FLOAT = static_cast<std::uint32_t>(NativeTag::floating);
constexpr std::uint32_t TAG_CLOSURE = static_cast<std::uint32_t>(NativeTag::closure);

inline std::int32_t slot_disp(std::uint32_t slot) noexcept {
    return static_cast<std::int32_t>(slot * 16u);
}
inline std::uint32_t frame_size(std::uint32_t slots) noexcept {
    return ((slots * 16u + 32u + 15u) / 16u) * 16u;
}
inline std::int32_t local_offset(std::uint32_t slots, std::uint32_t which) noexcept {
    return static_cast<std::int32_t>(slots * 16u + which * 8u);
}

inline void store_tag(CodeBuffer& buf, int base, std::int32_t disp, std::uint32_t tag) {
    buf.mov_mr32_imm(base, disp, tag);
}
inline void store_qword(CodeBuffer& buf, int base, std::int32_t disp, std::uint64_t value) {
    buf.mov_ri64(RAX, value);
    buf.mov_mr64(base, disp, RAX);
}
inline void store_value(CodeBuffer& buf, int base, std::int32_t disp,
                        const NativeValue& value) {
    store_tag(buf, base, disp, value.tag);
    store_qword(buf, base, disp + 8, value.bits);
}
inline void copy_value(CodeBuffer& buf, int dst_base, std::int32_t dst,
                       int src_base, std::int32_t src) {
    buf.mov_rm64(RAX, src_base, src);
    buf.mov_mr64(dst_base, dst, RAX);
    buf.mov_rm64(RAX, src_base, src + 8);
    buf.mov_mr64(dst_base, dst + 8, RAX);
}

inline void emit_step(CodeBuffer& buf, int epilogue) {
    buf.inc_mem64(RBX, static_cast<std::int32_t>(offsetof(NativeContext, steps)));
    buf.mov_rm64(RAX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, steps)));
    buf.alu_rm64(0x3b, RAX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, step_limit)));
    const int ok = buf.new_label();
    buf.jcc_label(6, ok);  // jbe: steps <= limit
    buf.mov_ri32(RAX, static_cast<std::uint32_t>(NativeStatus::limit));
    buf.mov_mr32(RBX, static_cast<std::int32_t>(offsetof(NativeContext, status)), RAX);
    buf.jmp_label(epilogue);
    buf.bind(ok);
}

/// Shared helper call: `helper(ctx, dst, lhs, rhs, op)`, then propagate a
/// non-zero status through the epilogue.
inline void emit_binary_helper(CodeBuffer& buf, int epilogue, std::int32_t dst,
                               std::int32_t lhs, std::int32_t rhs,
                               std::uint32_t op, std::int32_t helper_offset) {
    buf.lea(RDI, RBX, 0);
    buf.lea(RSI, R14, dst);
    buf.lea(RDX, R14, lhs);
    buf.lea(RCX, R14, rhs);
    buf.mov_ri32(R8, op);
    buf.mov_rm64(RAX, RBX, helper_offset);
    buf.call_rax();
    buf.test32(RAX, RAX);
    const int ok = buf.new_label();
    buf.jcc_label(4, ok);  // je ok
    buf.jmp_label(epilogue);
    buf.bind(ok);
}

/// Integer/float fast paths for ADD/SUB/MUL, with the shared helper for every
/// mixed, non-numeric or error case. The byte sequences contain real
/// `add/sub/imul` and `addsd/subsd/mulsd` instructions.
inline void emit_arith(CodeBuffer& buf, int epilogue, std::uint32_t op,
                       std::int32_t dst, std::int32_t lhs, std::int32_t rhs) {
    const int helper = buf.new_label();
    const int maybe_float = buf.new_label();
    const int done = buf.new_label();
    buf.mov_rm32(RAX, R14, lhs);
    buf.mov_rm32(RCX, R14, rhs);
    buf.cmp_ri32(RAX, TAG_INT);
    buf.jcc_label(5, maybe_float);  // jne
    buf.cmp_ri32(RCX, TAG_INT);
    buf.jcc_label(5, maybe_float);
    buf.mov_rm64(RAX, R14, lhs + 8);
    switch (op) {
    case static_cast<std::uint32_t>(NativeArith::add):
        buf.alu_rm64(0x03, RAX, R14, rhs + 8); break;  // add rax,[r14+rhs]
    case static_cast<std::uint32_t>(NativeArith::sub):
        buf.alu_rm64(0x2b, RAX, R14, rhs + 8); break;  // sub rax,[r14+rhs]
    case static_cast<std::uint32_t>(NativeArith::mul):
        buf.mov_rm64(RCX, R14, rhs + 8);
        buf.imul_rr64(RAX, RCX); break;
    default:
        buf.jmp_label(helper);
    }
    if (op != static_cast<std::uint32_t>(NativeArith::add) &&
        op != static_cast<std::uint32_t>(NativeArith::sub) &&
        op != static_cast<std::uint32_t>(NativeArith::mul)) {
        buf.bind(maybe_float);
        buf.bind(helper);
        emit_binary_helper(buf, epilogue, dst, lhs, rhs, op,
                           static_cast<std::int32_t>(offsetof(NativeContext, arith)));
        buf.bind(done);
        return;
    }
    store_tag(buf, R14, dst, TAG_INT);
    buf.mov_mr64(R14, dst + 8, RAX);
    buf.jmp_label(done);
    buf.bind(maybe_float);
    buf.mov_rm32(RAX, R14, lhs);
    buf.mov_rm32(RCX, R14, rhs);
    buf.cmp_ri32(RAX, TAG_FLOAT);
    buf.jcc_label(5, helper);
    buf.cmp_ri32(RCX, TAG_FLOAT);
    buf.jcc_label(5, helper);
    buf.movsd_load(XMM0, R14, lhs + 8);
    buf.movsd_load(XMM1, R14, rhs + 8);
    switch (op) {
    case static_cast<std::uint32_t>(NativeArith::add): buf.addsd(XMM0, XMM1); break;
    case static_cast<std::uint32_t>(NativeArith::sub): buf.subsd(XMM0, XMM1); break;
    default: buf.mulsd(XMM0, XMM1); break;
    }
    store_tag(buf, R14, dst, TAG_FLOAT);
    buf.movsd_store(R14, dst + 8, XMM0);
    buf.jmp_label(done);
    buf.bind(helper);
    emit_binary_helper(buf, epilogue, dst, lhs, rhs, op,
                       static_cast<std::int32_t>(offsetof(NativeContext, arith)));
    buf.bind(done);
}

/// Integer fast path, float fast path for UNM, helper otherwise.
inline void emit_unary(CodeBuffer& buf, int epilogue, std::uint32_t op,
                       std::int32_t dst, std::int32_t src) {
    const int helper = buf.new_label();
    const int done = buf.new_label();
    if (op == static_cast<std::uint32_t>(NativeArith::unm)) {
        buf.mov_rm32(RAX, R14, src);
        buf.cmp_ri32(RAX, TAG_INT);
        buf.jcc_label(5, helper);
        buf.mov_rm64(RAX, R14, src + 8);
        buf.neg64(RAX);
        store_tag(buf, R14, dst, TAG_INT);
        buf.mov_mr64(R14, dst + 8, RAX);
        buf.jmp_label(done);
        buf.bind(helper);
        // Float negation via the shared helper; it also handles errors.
        buf.lea(RDI, RBX, 0);
        buf.lea(RSI, R14, dst);
        buf.lea(RDX, R14, src);
        buf.lea(RCX, R14, src);
        buf.mov_ri32(R8, op);
        buf.mov_rm64(RAX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, arith)));
        buf.call_rax();
        buf.test32(RAX, RAX);
        const int ok = buf.new_label();
        buf.jcc_label(4, ok);
        buf.jmp_label(epilogue);
        buf.bind(ok);
        buf.jmp_label(done);
    } else {
        emit_binary_helper(buf, epilogue, dst, src, src, op,
                           static_cast<std::int32_t>(offsetof(NativeContext, arith)));
    }
    buf.bind(done);
}

/// Integer and SSE2 float comparisons with a NaN-aware unordered path, then
/// the shared helper for mixed/other types. `setcc`/`ucomisd` are real
/// machine-code comparisons; the result is a tagged boolean.
inline void emit_compare(CodeBuffer& buf, int epilogue, std::uint32_t op,
                         std::int32_t dst, std::int32_t lhs, std::int32_t rhs) {
    const int maybe_float = buf.new_label();
    const int helper = buf.new_label();
    const int unordered = buf.new_label();
    const int store = buf.new_label();
    const int done = buf.new_label();
    std::uint8_t signed_cc = 4;
    std::uint8_t float_cc = 4;
    switch (static_cast<NativeCompare>(op)) {
    case NativeCompare::eq: signed_cc = 4; float_cc = 4; break;   // sete
    case NativeCompare::ne: signed_cc = 5; float_cc = 5; break;   // setne
    case NativeCompare::lt: signed_cc = 12; float_cc = 2; break;  // setl/setb
    case NativeCompare::le: signed_cc = 14; float_cc = 6; break;  // setle/setbe
    case NativeCompare::gt: signed_cc = 15; float_cc = 7; break;  // setg/seta
    case NativeCompare::ge: signed_cc = 13; float_cc = 3; break;  // setge/setae
    }
    buf.mov_rm32(RAX, R14, lhs);
    buf.mov_rm32(RCX, R14, rhs);
    buf.cmp_ri32(RAX, TAG_INT);
    buf.jcc_label(5, maybe_float);
    buf.cmp_ri32(RCX, TAG_INT);
    buf.jcc_label(5, maybe_float);
    buf.mov_rm64(RAX, R14, lhs + 8);
    buf.mov_rm64(RCX, R14, rhs + 8);
    buf.cmp_rr64(RAX, RCX);
    buf.setcc(signed_cc, RAX);
    buf.movzx8_32(RCX, RAX);
    buf.jmp_label(store);
    buf.bind(maybe_float);
    buf.mov_rm32(RAX, R14, lhs);
    buf.mov_rm32(RCX, R14, rhs);
    buf.cmp_ri32(RAX, TAG_FLOAT);
    buf.jcc_label(5, helper);
    buf.cmp_ri32(RCX, TAG_FLOAT);
    buf.jcc_label(5, helper);
    buf.movsd_load(XMM0, R14, lhs + 8);
    buf.movsd_load(XMM1, R14, rhs + 8);
    buf.ucomisd(XMM0, XMM1);
    buf.jcc_label(10, unordered);  // jp
    buf.setcc(float_cc, RAX);
    buf.movzx8_32(RCX, RAX);
    buf.jmp_label(store);
    buf.bind(unordered);
    buf.mov_ri32(RCX, static_cast<NativeCompare>(op) == NativeCompare::ne ? 1u : 0u);
    buf.jmp_label(store);
    buf.bind(helper);
    emit_binary_helper(buf, epilogue, dst, lhs, rhs, op,
                       static_cast<std::int32_t>(offsetof(NativeContext, compare)));
    buf.jmp_label(done);
    buf.bind(store);
    store_tag(buf, R14, dst, TAG_BOOL);
    buf.mov_mr64(R14, dst + 8, RCX);
    buf.bind(done);
}

inline void emit_not(CodeBuffer& buf, std::int32_t dst, std::int32_t src) {
    const int true_result = buf.new_label();
    const int false_result = buf.new_label();
    const int store = buf.new_label();
    buf.mov_rm32(RAX, R14, src);
    buf.test32(RAX, RAX);
    buf.jcc_label(4, true_result);  // nil -> true
    buf.cmp_ri32(RAX, TAG_BOOL);
    buf.jcc_label(5, false_result);
    buf.mov_rm64(RAX, R14, src + 8);
    buf.test32(RAX, RAX);
    buf.jcc_label(5, false_result);  // true -> false
    buf.bind(true_result);
    buf.mov_ri32(RCX, 1);
    buf.jmp_label(store);
    buf.bind(false_result);
    buf.mov_ri32(RCX, 0);
    buf.bind(store);
    store_tag(buf, R14, dst, TAG_BOOL);
    buf.mov_mr64(R14, dst + 8, RCX);
}

inline void emit_load_constant(CodeBuffer& buf, std::int32_t dst, const Value& value) {
    NativeValue native;
    if (!to_native_value(value, native)) native = NativeValue::nil();
    store_value(buf, R14, dst, native);
}

inline void emit_return(CodeBuffer& buf, int epilogue, const Prototype& proto,
                        const Instruction& in, std::int32_t loc_open_base,
                        std::int32_t loc_open_count) {
    (void)proto;
    if (in.b == kOpen) {
        const int use_count = buf.new_label();
        const int copied = buf.new_label();
        const int loop = buf.new_label();
        buf.mov_rm32(RAX, R14, loc_open_count);
        // The verifier requires open_base >= in.a. Include the fixed
        // results before the trailing open call when computing the count.
        buf.mov_rm32(RCX, R14, loc_open_base);
        buf.alu_rr64(0x01, RAX, RCX);  // add rax, rcx
        buf.mov_ri32(RDX, in.a);
        buf.alu_rr64(0x29, RAX, RDX);  // sub rax, rdx
        buf.cmp_rr32(R15, RAX);
        buf.jcc_label(3, use_count);  // capacity >= count
        buf.mov_rr64(RAX, R15);
        buf.bind(use_count);
        buf.mov_mr32(R13, 0, RAX);
        buf.lea(RSI, R14, slot_disp(in.a));
        buf.mov_rr64(RDI, R12);
        buf.mov_rr64(RDX, RAX);
        buf.test32(RDX, RDX);
        buf.jcc_label(4, copied);
        buf.bind(loop);
        copy_value(buf, RDI, 0, RSI, 0);
        buf.add_ri8(RSI, 16);
        buf.add_ri8(RDI, 16);
        buf.dec32(RDX);
        buf.jcc_label(5, loop);
        buf.bind(copied);
        buf.xor32(RAX, RAX);
        buf.jmp_label(epilogue);
        return;
    }
    const std::uint32_t count = in.b;
    const int no_clamp = buf.new_label();
    buf.mov_ri32(RAX, count);
    buf.cmp_rr32(R15, RAX);
    buf.jcc_label(3, no_clamp);
    buf.mov_rr64(RAX, R15);
    buf.bind(no_clamp);
    buf.mov_mr32(R13, 0, RAX);
    for (std::uint32_t i = 0; i < count; ++i) {
        const int skip = buf.new_label();
        buf.cmp_ri32(R15, i + 1);
        buf.jcc_label(2, skip);
        copy_value(buf, R12, static_cast<std::int32_t>(i * 16), R14,
                   slot_disp(in.a + i));
        buf.bind(skip);
    }
    buf.xor32(RAX, RAX);
    buf.jmp_label(epilogue);
}

inline NativeArith arith_for(ccamr_opcode op) {
    switch (op) {
    case CCAMR_OP_UNM: return NativeArith::unm;
    case CCAMR_OP_ADD: return NativeArith::add;
    case CCAMR_OP_SUB: return NativeArith::sub;
    case CCAMR_OP_MUL: return NativeArith::mul;
    case CCAMR_OP_DIV: return NativeArith::div;
    case CCAMR_OP_IDIV: return NativeArith::idiv;
    case CCAMR_OP_MOD: return NativeArith::mod;
    case CCAMR_OP_POW: return NativeArith::pow;
    case CCAMR_OP_BNOT: return NativeArith::bnot;
    case CCAMR_OP_BAND: return NativeArith::band;
    case CCAMR_OP_BOR: return NativeArith::bor;
    case CCAMR_OP_BXOR: return NativeArith::bxor;
    case CCAMR_OP_SHL: return NativeArith::shl;
    case CCAMR_OP_SHR: return NativeArith::shr;
    default: return NativeArith::add;
    }
}

inline NativeCompare compare_for(ccamr_opcode op) {
    switch (op) {
    case CCAMR_OP_EQ: return NativeCompare::eq;
    case CCAMR_OP_NE: return NativeCompare::ne;
    case CCAMR_OP_LT: return NativeCompare::lt;
    case CCAMR_OP_LE: return NativeCompare::le;
    case CCAMR_OP_GT: return NativeCompare::gt;
    default: return NativeCompare::ge;
    }
}

inline void emit_call(CodeBuffer& buf, int epilogue, const Prototype& proto,
                      const Instruction& in, std::int32_t loc_tmp,
                      std::int32_t loc_open_base, std::int32_t loc_open_count) {
    const int type_error = buf.new_label();
    const int dispatch = buf.new_label();
    buf.mov_rm32(RAX, R14, slot_disp(in.b));
    buf.cmp_ri32(RAX, TAG_CLOSURE);
    buf.jcc_label(5, type_error);
    buf.mov_rm32(RCX, R14, slot_disp(in.b) + 8);
    buf.mov_rm32(RDX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, function_count)));
    buf.cmp_rr32(RCX, RDX);
    buf.jcc_label(3, type_error);  // jae: index >= function_count
    buf.mov_rm64(RAX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, functions)));
    buf.mov_rm64_sib(RAX, RAX, RCX, 3);  // mov rax,[rax+rcx*8]
    buf.jmp_label(dispatch);
    buf.bind(type_error);
    buf.mov_ri32(RAX, static_cast<std::uint32_t>(NativeStatus::call_error));
    buf.mov_mr32(RBX, static_cast<std::int32_t>(offsetof(NativeContext, status)), RAX);
    buf.jmp_label(epilogue);
    buf.bind(dispatch);
    buf.mov_rr64(RDI, RBX);
    buf.lea(RSI, R14, slot_disp(in.b + 1));
    buf.mov_ri32(RDX, in.aux);
    if (in.op == CCAMR_OP_TAILCALL) {
        // Skip the entry's five-byte JMP. Keep the current frame and
        // its original output pointer, capacity and result count.
        buf.lea(RAX, RAX, 5);
        buf.u8(0xff); buf.modrm(3, 4, RAX);  // jmp rax
        return;
    }
    buf.lea(RCX, R14, slot_disp(in.a));
    buf.mov_ri32(R8, proto.num_slots - in.a);
    buf.lea(R9, R14, loc_tmp);
    buf.call_reg(RAX);
    buf.test32(RAX, RAX);
    const int call_ok = buf.new_label();
    buf.jcc_label(4, call_ok);
    buf.jmp_label(epilogue);
    buf.bind(call_ok);
    if (in.c == kOpen) {
        buf.mov_rm32(RCX, R14, loc_tmp);
        buf.mov_ri32(RAX, in.a);
        buf.mov_mr32(R14, loc_open_base, RAX);
        buf.mov_mr32(R14, loc_open_count, RCX);
    } else {
        for (std::uint32_t i = 0; i < in.c; ++i) {
            const int have = buf.new_label();
            buf.mov_rm32(RAX, R14, loc_tmp);
            buf.cmp_ri32(RAX, i);
            buf.jcc_label(7, have);  // ja: result present
            store_value(buf, R14, slot_disp(in.a + i), NativeValue::nil());
            buf.bind(have);
        }
    }
}

inline bool emit_prototype(const Program& program, std::uint32_t index, std::uint32_t slots,
                           NativeFunctionCode& out, std::string& error) {
    const Prototype& proto = program.functions[index];
    const std::uint32_t frame = detail::frame_size(slots);
    if (frame > 0x7fffffffU) {
        error = "prototype '" + proto.name + "': native frame too large";
        return false;
    }
    const std::int32_t loc_open_base = detail::local_offset(slots, 0);
    const std::int32_t loc_open_count = detail::local_offset(slots, 1);
    const std::int32_t loc_tmp = detail::local_offset(slots, 2);
    detail::CodeBuffer buf;
    std::vector<int> pc_labels(proto.code.size());
    for (int& label : pc_labels) label = buf.new_label();
    const int epilogue = buf.new_label();
    const int enter = buf.new_label(), parameters = buf.new_label();
    buf.jmp_label(enter);
    buf.jmp_label(parameters);  // tail entry, same physical slot count across the module
    buf.bind(enter);
    buf.push(RBX); buf.push(R12); buf.push(R13); buf.push(R14); buf.push(R15);
    buf.mov_rr64(RBX, RDI);
    buf.mov_rr64(R12, RCX);
    buf.mov_rr64(R13, R9);
    buf.mov_rr32(R15, R8);
    buf.sub_rsp(frame);
    buf.mov_rr64(R14, RSP);
    buf.mov_rr64(RDI, R14);
    buf.mov_ri32(RCX, frame / 8);
    buf.xor32(RAX, RAX);
    buf.rep_stosq();
    buf.bind(parameters);
    const std::uint32_t params = proto.num_params < slots ? proto.num_params : slots;
    for (std::uint32_t i = 0; i < params; ++i) {
        const int skip = buf.new_label();
        buf.cmp_ri32(RDX, i + 1);
        const int missing = buf.new_label();
        buf.jcc_label(2, missing);
        detail::copy_value(buf, R14, detail::slot_disp(i), RSI,
                           static_cast<std::int32_t>(i * 16));
        buf.jmp_label(skip);
        buf.bind(missing);
        detail::store_value(buf, R14, detail::slot_disp(i), NativeValue::nil());
        buf.bind(skip);
    }

    for (std::size_t pc = 0; pc < proto.code.size(); ++pc) {
        buf.bind(pc_labels[pc]);
        detail::emit_step(buf, epilogue);
        const Instruction& in = proto.code[pc];
        switch (in.op) {
        case CCAMR_OP_NOP:
        case CCAMR_OP_SAFEPOINT:
            break;
        case CCAMR_OP_LOADK:
            detail::emit_load_constant(buf, detail::slot_disp(in.a), proto.constants[in.b]);
            break;
        case CCAMR_OP_LOADNIL:
            detail::store_value(buf, R14, detail::slot_disp(in.a), NativeValue::nil());
            break;
        case CCAMR_OP_LOADBOOL:
            detail::store_value(buf, R14, detail::slot_disp(in.a),
                                NativeValue::boolean(in.b != 0));
            break;
        case CCAMR_OP_MOVE:
            detail::copy_value(buf, R14, detail::slot_disp(in.a), R14,
                               detail::slot_disp(in.b));
            break;
        case CCAMR_OP_ADD: case CCAMR_OP_SUB: case CCAMR_OP_MUL:
        case CCAMR_OP_DIV: case CCAMR_OP_IDIV: case CCAMR_OP_MOD:
        case CCAMR_OP_POW: case CCAMR_OP_BAND: case CCAMR_OP_BOR:
        case CCAMR_OP_BXOR: case CCAMR_OP_SHL: case CCAMR_OP_SHR:
            detail::emit_arith(buf, epilogue,
                               static_cast<std::uint32_t>(detail::arith_for(in.op)),
                               detail::slot_disp(in.a), detail::slot_disp(in.b),
                               detail::slot_disp(in.c));
            break;
        case CCAMR_OP_UNM:
        case CCAMR_OP_BNOT:
            detail::emit_unary(buf, epilogue,
                               static_cast<std::uint32_t>(detail::arith_for(in.op)),
                               detail::slot_disp(in.a), detail::slot_disp(in.b));
            break;
        case CCAMR_OP_EQ: case CCAMR_OP_NE: case CCAMR_OP_LT:
        case CCAMR_OP_LE: case CCAMR_OP_GT: case CCAMR_OP_GE:
            detail::emit_compare(buf, epilogue,
                                 static_cast<std::uint32_t>(detail::compare_for(in.op)),
                                 detail::slot_disp(in.a), detail::slot_disp(in.b),
                                 detail::slot_disp(in.c));
            break;
        case CCAMR_OP_NOT:
            detail::emit_not(buf, detail::slot_disp(in.a), detail::slot_disp(in.b));
            break;
        case CCAMR_OP_CLOSURE:
            detail::store_value(buf, R14, detail::slot_disp(in.a),
                                NativeValue::closure(in.b));
            break;
        case CCAMR_OP_CALL: case CCAMR_OP_TAILCALL:
            detail::emit_call(buf, epilogue, proto, in, loc_tmp,
                              loc_open_base, loc_open_count);
            break;
        case CCAMR_OP_JMP:
            buf.jmp_label(pc_labels[in.a]);
            break;
        case CCAMR_OP_BRANCH: {
            const int is_false = buf.new_label();
            const int done = buf.new_label();
            buf.mov_rm32(RAX, R14, detail::slot_disp(in.a));
            buf.test32(RAX, RAX);
            buf.jcc_label(4, is_false);  // nil
            buf.cmp_ri32(RAX, TAG_BOOL);
            buf.jcc_label(5, pc_labels[in.b]);
            buf.mov_rm64(RAX, R14, detail::slot_disp(in.a) + 8);
            buf.test32(RAX, RAX);
            buf.jcc_label(5, pc_labels[in.b]);
            buf.bind(is_false);
            buf.jmp_label(pc_labels[in.c]);
            buf.bind(done);
            break;
        }
        case CCAMR_OP_RETURN:
            detail::emit_return(buf, epilogue, proto, in, loc_open_base, loc_open_count);
            break;
        case CCAMR_OP_ERROR:
            buf.mov_rr64(RDI, RBX);
            buf.lea(RSI, R14, detail::slot_disp(in.a));
            buf.mov_rm64(RAX, RBX, static_cast<std::int32_t>(offsetof(NativeContext, error)));
            buf.call_rax();
            buf.mov_ri32(RAX, static_cast<std::uint32_t>(NativeStatus::raised));
            buf.jmp_label(epilogue);
            break;
        default:
            error = "prototype '" + proto.name + "': instruction became unsupported";
            return false;
        }
    }
    buf.bind(epilogue);
    buf.add_rsp(frame);
    buf.pop(R15); buf.pop(R14); buf.pop(R13); buf.pop(R12); buf.pop(RBX);
    buf.ret();
    buf.resolve();
    out.name = proto.name;
    out.code = std::move(buf.bytes);
    out.num_slots = slots;
    out.num_params = proto.num_params;
    return true;
}

}  // namespace detail

/// True when this translation unit can allocate and execute W^X pages.
inline bool host_supports_jit() noexcept {
#if CCAMR_NATIVE_AMD64_HOST
    return true;
#else
    return false;
#endif
}

inline NativeModule NativeModule::compile(const Program& program, Limits limits) {
    NativeModule module;
    if (!host_supports_jit()) {
        module.error_ = "native amd64 backend is only executable on Linux x86-64";
        return module;
    }
    try {
        verify(program, limits);
    } catch (const Error& error) {
        module.error_ = std::string("native subset rejected: ") + error.what();
        return module;
    } catch (const std::exception& error) {
        module.error_ = std::string("native subset rejected: ") + error.what();
        return module;
    }
    if (program.functions.empty() || program.main >= program.functions.size()) {
        module.error_ = "native subset rejected: program has no valid entry prototype";
        return module;
    }
    for (std::uint32_t i = 0; i < program.functions.size(); ++i) {
        std::string error;
        if (!detail::validate_prototype(program, i, limits, error)) {
            module.error_ = error;
            return module;
        }
    }
    std::vector<NativeFunctionCode> functions;
    functions.reserve(program.functions.size());
    std::uint32_t physical_slots = 0;
    for (const auto& proto : program.functions)
        physical_slots = std::max(physical_slots, proto.num_slots);
    for (std::uint32_t i = 0; i < program.functions.size(); ++i) {
        NativeFunctionCode code;
        std::string error;
        if (!detail::emit_prototype(program, i, physical_slots, code, error)) {
            module.error_ = error;
            return module;
        }
        code.entry_offset = 0;
        functions.push_back(std::move(code));
    }
    std::size_t total = 0;
    for (NativeFunctionCode& code : functions) {
        total = (total + 15u) & ~std::size_t{15u};
        code.entry_offset = total;
        total += code.code.size();
    }
    total = (total + 15u) & ~std::size_t{15u};
    if (total == 0) {
        module.error_ = "native subset rejected: empty machine image";
        return module;
    }
    std::vector<std::uint8_t> image(total, 0x90);  // inter-function padding: NOP
    for (const NativeFunctionCode& code : functions) {
        std::memcpy(image.data() + code.entry_offset, code.code.data(), code.code.size());
    }
#if CCAMR_NATIVE_AMD64_HOST
    const long page = ::sysconf(_SC_PAGESIZE);
    if (page <= 0) {
        module.error_ = "native backend: cannot determine page size";
        return module;
    }
    const std::size_t rounded =
        ((total + static_cast<std::size_t>(page) - 1) / static_cast<std::size_t>(page)) *
        static_cast<std::size_t>(page);
    void* mapping = ::mmap(nullptr, rounded, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping == MAP_FAILED) {
        module.error_ = "native backend: mmap failed";
        return module;
    }
    std::memcpy(mapping, image.data(), total);
    if (::mprotect(mapping, rounded, PROT_READ | PROT_EXEC) != 0) {
        ::munmap(mapping, rounded);
        module.error_ = "native backend: mprotect RX failed";
        return module;
    }
    module.mapping_ = mapping;
    module.mapping_size_ = rounded;
#else
    module.error_ = "native amd64 backend is only executable on Linux x86-64";
    return module;
#endif
    module.entries_.reserve(functions.size());
    for (const NativeFunctionCode& code : functions) {
        module.entries_.push_back(reinterpret_cast<NativeEntry>(
            static_cast<std::uint8_t*>(module.mapping_) + code.entry_offset));
    }
    module.functions_ = std::move(functions);
    module.image_ = std::move(image);
    module.context_ = NativeContext{};
    module.context_.functions = module.entries_.data();
    module.context_.function_count = static_cast<std::uint32_t>(module.entries_.size());
    module.context_.arith = &native_arith_impl;
    module.context_.compare = &native_compare_impl;
    module.context_.error = &native_error_impl;
    module.main_ = program.main;
    module.supported_ = true;
    module.error_.clear();
    return module;
}

// Clang's function-type sanitizer reads a compiler signature before each
// indirect target. Raw JIT entry points have no signature or preceding bytes.
#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
inline NativeModule::Execution NativeModule::execute(const std::vector<Value>& args,
                                                     Limits limits) {
    Execution execution;
    if (!supported_ || mapping_ == nullptr || entries_.empty()) {
        execution.error = error_.empty() ? "native module is not compiled" : error_;
        return execution;
    }
    context_.steps = 0;
    context_.status = 0;
    context_.step_limit = static_cast<std::uint64_t>(limits.instructions);
    context_.message[0] = '\0';
    std::vector<NativeValue> native_args;
    native_args.reserve(args.size());
    for (const Value& value : args) {
        NativeValue native;
        if (!to_native_value(value, native)) {
            execution.status = NativeStatus::unsupported;
            execution.error = "native entry arguments must be nil/boolean/number";
            return execution;
        }
        native_args.push_back(native);
    }
    const std::uint32_t capacity = functions_[main_].num_slots == 0
                                       ? 1u
                                       : functions_[main_].num_slots;
    std::vector<NativeValue> out(capacity, NativeValue::nil());
    std::uint32_t count = 0;
    const std::int32_t status = entries_[main_](
        &context_, native_args.empty() ? nullptr : native_args.data(),
        static_cast<std::uint32_t>(native_args.size()), out.data(), capacity, &count);
    execution.steps = context_.steps;
    execution.status = static_cast<NativeStatus>(status != 0 ? status : context_.status);
    if (status == 0 && context_.status == 0) {
        if (count > capacity) count = capacity;
        execution.results.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            if (out[i].tag == static_cast<std::uint32_t>(NativeTag::closure)) {
                execution.ok = false;
                execution.status = NativeStatus::unsupported;
                execution.error = "native result closure cannot cross the Value boundary";
                execution.results.clear();
                return execution;
            }
            execution.results.push_back(from_native_value(out[i]));
        }
        execution.ok = true;
        return execution;
    }
    execution.ok = false;
    if (context_.message[0] != '\0') {
        execution.error = context_.message;
    } else {
        execution.error = to_string(execution.status);
    }
    return execution;
}

// ---------------------------------------------------------------------------
// Relocatable ELF64 object emission (amd64 subset evidence)
// ---------------------------------------------------------------------------
//
// `emit_relocatable` produces a real, deterministic, *relocatable* ELF64 object
// (`ET_REL`, `EM_X86_64`) for the same documented verified-bytecode subset the
// in-process emitter accepts. It is evidence at the object level: sections with
// contents and flags, a symbol table (file/section/local/global/undefined), and
// `SHT_RELA` relocations against both an undefined function symbol and a local
// rodata symbol. It is *not* a linkable Lua runtime artifact: the runtime
// helpers are inline header-only C++ functions, so the undefined symbol
// `ccamr_native_arith_impl` is exactly the address a linker would have to
// resolve; no linker is run and none is required for a consumer.
//
// Layout (fixed, so tests can assert it): `.text` (`ccamr_native_entry` wrapper
// followed by the lowered program image as `ccamr_native_program`), `.rodata`
// (`ccamr_native_banner`), `.data` (16-byte `ccamr_native_abi` record),
// `.rela.text`, `.symtab`, `.strtab`, `.shstrtab`.
namespace native_object {

/// ELF constants this emitter uses (x86-64 psABI).
inline constexpr std::uint16_t elf_type_rel = 1;            ///< ET_REL
inline constexpr std::uint16_t elf_machine_x86_64 = 62;     ///< EM_X86_64
inline constexpr std::uint16_t sht_progbits = 1;
inline constexpr std::uint16_t sht_symtab = 2;
inline constexpr std::uint16_t sht_strtab = 3;
inline constexpr std::uint16_t sht_rela = 4;
inline constexpr std::uint64_t shf_write = 1;
inline constexpr std::uint64_t shf_alloc = 2;
inline constexpr std::uint64_t shf_execinstr = 4;
inline constexpr std::uint8_t stb_local = 0;
inline constexpr std::uint8_t stb_global = 1;
inline constexpr std::uint8_t stt_notype = 0;
inline constexpr std::uint8_t stt_object = 1;
inline constexpr std::uint8_t stt_func = 2;
inline constexpr std::uint8_t stt_section = 3;
inline constexpr std::uint8_t stt_file = 4;
inline constexpr std::uint16_t shn_undef = 0;
inline constexpr std::uint16_t shn_abs = 0xfff1;
inline constexpr std::uint32_t r_x86_64_pc32 = 2;   ///< 32-bit PC-relative
inline constexpr std::uint32_t r_x86_64_plt32 = 4;  ///< 32-bit PLT-relative

/// One entry of the emitted `.symtab`, also returned to the caller so a test
/// can check the emitter's intent without re-implementing name resolution.
struct SymbolInfo {
    std::string name;
    std::uint16_t section = shn_undef;  ///< section index; 0 = undefined
    std::uint64_t value = 0;
    std::uint64_t size = 0;
    std::uint8_t type = stt_notype;
    std::uint8_t bind = stb_local;
    bool is_undefined() const noexcept { return section == shn_undef && bind == stb_global; }
};

/// One `R_X86_64_*` entry of the emitted `.rela.text`.
struct RelocationInfo {
    std::string symbol;          ///< target symbol name (resolved for the test)
    std::uint64_t offset = 0;    ///< offset inside `.text`
    std::uint32_t type = 0;      ///< `r_x86_64_pc32` / `r_x86_64_plt32`
    std::int64_t addend = 0;
};

/// Emitted object plus the structural facts about it.
struct ObjectImage {
    bool ok = false;
    std::string error{};
    std::vector<std::uint8_t> elf{};      ///< the complete object file
    std::vector<std::uint8_t> text{};
    std::vector<std::uint8_t> rodata{};
    std::vector<std::uint8_t> data{};
    std::vector<SymbolInfo> symbols{};
    std::vector<RelocationInfo> relocations{};
    std::uint64_t entry_offset = 0;    ///< `.text` offset of the entry wrapper
    std::uint64_t entry_size = 0;      ///< bytes of the entry wrapper
    std::uint64_t program_offset = 0;  ///< `.text` offset of the lowered image
    std::uint64_t text_section = 0;    ///< section index of `.text`
    std::uint64_t rela_text_section = 0;
    std::uint64_t symtab_section = 0;
};

/// Names embedded in the object. Deterministic defaults; a test may override the
/// banner to prove the bytes follow the request.
struct ObjectOptions {
    std::string file_symbol = "ccamr_native_amd64.hpp";
    std::string banner = "ccamr-amd64-object/1";
};

namespace detail {

inline void put16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    for (int i = 0; i < 2; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
inline void put32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
inline void put64(std::vector<std::uint8_t>& out, std::uint64_t value) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
}
inline void pad_to(std::vector<std::uint8_t>& out, std::size_t alignment, std::uint8_t fill = 0) {
    while (out.size() % alignment != 0) out.push_back(fill);
}
inline std::uint64_t align_up(std::uint64_t value, std::uint64_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

/// Growable string table (`\0` first, deduplicating identical names).
struct StringTable {
    std::vector<std::uint8_t> bytes{std::uint8_t{0}};
    std::uint32_t add(std::string_view text) {
        for (std::size_t i = 1; i < bytes.size();) {
            const std::size_t start = i;
            while (i < bytes.size() && bytes[i] != 0) ++i;
            if (std::string_view(reinterpret_cast<const char*>(bytes.data() + start), i - start) ==
                text)
                return static_cast<std::uint32_t>(start);
            ++i;  // skip the terminator
        }
        const std::uint32_t offset = static_cast<std::uint32_t>(bytes.size());
        for (char c : text) bytes.push_back(static_cast<std::uint8_t>(c));
        bytes.push_back(0);
        return offset;
    }
};

/// The documented entry wrapper: a frame, a RIP-relative rodata load, one
/// PLT-relative call into the runtime arithmetic helper, then `ret`.
/// `lea_offset`/`call_offset` are the positions of the two relocation fields.
inline std::vector<std::uint8_t> entry_wrapper(std::size_t& lea_offset, std::size_t& call_offset) {
    std::vector<std::uint8_t> code{0x55, 0x48, 0x89, 0xe5};      // push rbp; mov rbp,rsp
    lea_offset = code.size() + 3u;                               // 48 8d 05 <disp32>
    for (std::uint8_t byte : {std::uint8_t{0x48}, std::uint8_t{0x8d}, std::uint8_t{0x05},
                              std::uint8_t{0}, std::uint8_t{0}, std::uint8_t{0},
                              std::uint8_t{0}})
        code.push_back(byte);
    for (std::uint8_t byte : {std::uint8_t{0x48}, std::uint8_t{0x8b}, std::uint8_t{0x00}})
        code.push_back(byte);                                    // mov rax,[rax]
    call_offset = code.size() + 1u;                              // e8 <disp32>
    for (std::uint8_t byte : {std::uint8_t{0xe8}, std::uint8_t{0}, std::uint8_t{0},
                              std::uint8_t{0}, std::uint8_t{0}})
        code.push_back(byte);
    for (std::uint8_t byte : {std::uint8_t{0x48}, std::uint8_t{0x89}, std::uint8_t{0xec},
                              std::uint8_t{0x5d}, std::uint8_t{0xc3}})
        code.push_back(byte);                                    // mov rsp,rbp; pop rbp; ret
    return code;
}

}  // namespace detail

/// Emit the relocatable object for `program`. Refuses (`ok == false` with a
/// precise `error`) exactly when the in-process amd64 emitter refuses the
/// program, so the object never claims a larger subset than the tested one.
inline ObjectImage emit_relocatable(const Program& program, Limits limits = {},
                                    ObjectOptions options = {}) {
    ObjectImage image_out;
    NativeModule module = NativeModule::compile(program, limits);
    if (!module.supported()) {
        image_out.error = module.error().empty() ? "native amd64 subset unavailable"
                                                : module.error();
        return image_out;
    }
    std::size_t lea_offset = 0;
    std::size_t call_offset = 0;
    std::vector<std::uint8_t> wrapper = detail::entry_wrapper(lea_offset, call_offset);
    const std::vector<std::uint8_t>& body = module.image();
    image_out.entry_offset = 0;
    image_out.program_offset = detail::align_up(wrapper.size(), 16);
    std::vector<std::uint8_t> text = wrapper;
    text.resize(static_cast<std::size_t>(image_out.program_offset), std::uint8_t{0x90});
    text.insert(text.end(), body.begin(), body.end());

    std::vector<std::uint8_t> rodata(options.banner.begin(), options.banner.end());
    rodata.push_back(0);
    std::vector<std::uint8_t> data;
    for (char c : std::string("CCAMRA64")) data.push_back(static_cast<std::uint8_t>(c));
    detail::put32(data, 0x00010000u);  // object ABI 1.0
    detail::put32(data, 0u);           // reserved flags

    image_out.text = text;
    image_out.rodata = rodata;
    image_out.data = data;
    image_out.relocations.push_back(
        RelocationInfo{"ccamr_native_banner", lea_offset, r_x86_64_pc32, -4});
    image_out.relocations.push_back(
        RelocationInfo{"ccamr_native_arith_impl", call_offset, r_x86_64_plt32, -4});
    image_out.entry_size = wrapper.size();
    // `symbols[0]` is the null symbol; the ELF symbol index equals this vector's
    // index, so relocations and the emitted `.symtab` agree by construction.
    image_out.symbols.push_back(SymbolInfo{});
    image_out.symbols.push_back(SymbolInfo{options.file_symbol, shn_abs, 0, 0, stt_file, stb_local});
    image_out.symbols.push_back(SymbolInfo{".text", 1, 0, 0, stt_section, stb_local});
    image_out.symbols.push_back(SymbolInfo{".rodata", 2, 0, 0, stt_section, stb_local});
    image_out.symbols.push_back(SymbolInfo{".data", 3, 0, 0, stt_section, stb_local});
    image_out.symbols.push_back(SymbolInfo{"ccamr_native_entry", 1, image_out.entry_offset,
                                           wrapper.size(), stt_func, stb_global});
    image_out.symbols.push_back(SymbolInfo{"ccamr_native_program", 1, image_out.program_offset,
                                           body.size(), stt_func, stb_global});
    image_out.symbols.push_back(SymbolInfo{"ccamr_native_abi", 3, 0, data.size(), stt_object,
                                           stb_global});
    image_out.symbols.push_back(SymbolInfo{"ccamr_native_banner", 2, 0, rodata.size(),
                                           stt_object, stb_global});
    image_out.symbols.push_back(SymbolInfo{"ccamr_native_arith_impl", shn_undef, 0, 0,
                                           stt_notype, stb_global});

    // Section indices: 0 null, 1 .text, 2 .rodata, 3 .data, 4 .rela.text,
    // 5 .symtab, 6 .strtab, 7 .shstrtab.
    image_out.text_section = 1;
    image_out.rela_text_section = 4;
    image_out.symtab_section = 5;

    detail::StringTable strtab;
    detail::StringTable shstrtab;
    std::vector<std::uint32_t> symbol_names;
    symbol_names.reserve(image_out.symbols.size());
    symbol_names.push_back(0);  // null symbol has an empty name
    for (std::size_t i = 1; i < image_out.symbols.size(); ++i)
        symbol_names.push_back(strtab.add(image_out.symbols[i].name));

    std::vector<std::uint8_t> symtab;
    symtab.resize(24, 0);  // null symbol
    for (std::size_t i = 1; i < image_out.symbols.size(); ++i) {
        const SymbolInfo& symbol = image_out.symbols[i];
        detail::put32(symtab, symbol_names[i]);
        symtab.push_back(static_cast<std::uint8_t>((symbol.bind << 4) | (symbol.type & 0x0f)));
        symtab.push_back(0);  // st_other
        detail::put16(symtab, symbol.section);
        detail::put64(symtab, symbol.value);
        detail::put64(symtab, symbol.size);
    }

    std::vector<std::uint8_t> rela;
    for (const RelocationInfo& relocation : image_out.relocations) {
        std::uint32_t symbol_index = 0;
        for (std::size_t i = 1; i < image_out.symbols.size(); ++i)
            if (image_out.symbols[i].name == relocation.symbol) {
                symbol_index = static_cast<std::uint32_t>(i);
                break;
            }
        detail::put64(rela, relocation.offset);
        detail::put64(rela, (static_cast<std::uint64_t>(symbol_index) << 32) | relocation.type);
        detail::put64(rela, static_cast<std::uint64_t>(relocation.addend));
    }

    const std::uint32_t name_text = shstrtab.add(".text");
    const std::uint32_t name_rodata = shstrtab.add(".rodata");
    const std::uint32_t name_data = shstrtab.add(".data");
    const std::uint32_t name_rela = shstrtab.add(".rela.text");
    const std::uint32_t name_symtab = shstrtab.add(".symtab");
    const std::uint32_t name_strtab = shstrtab.add(".strtab");
    const std::uint32_t name_shstrtab = shstrtab.add(".shstrtab");

    // File layout: ehdr, then the section contents in index order, then shdrs.
    std::uint64_t offset = 64;
    const std::uint64_t off_text = offset;
    offset += detail::align_up(text.size(), 16);
    const std::uint64_t off_rodata = offset;
    offset += rodata.size();
    offset = detail::align_up(offset, 8);
    const std::uint64_t off_data = offset;
    offset += data.size();
    offset = detail::align_up(offset, 8);
    const std::uint64_t off_rela = offset;
    offset += rela.size();
    offset = detail::align_up(offset, 8);
    const std::uint64_t off_symtab = offset;
    offset += symtab.size();
    const std::uint64_t off_strtab = offset;
    offset += strtab.bytes.size();
    const std::uint64_t off_shstrtab = offset;
    offset += shstrtab.bytes.size();
    offset = detail::align_up(offset, 8);
    const std::uint64_t off_shdr = offset;

    std::vector<std::uint8_t>& elf = image_out.elf;
    elf.reserve(static_cast<std::size_t>(off_shdr) + 8u * 64u);
    elf.push_back(0x7f);
    elf.push_back('E');
    elf.push_back('L');
    elf.push_back('F');
    elf.push_back(2);  // ELFCLASS64
    elf.push_back(1);  // ELFDATA2LSB
    elf.push_back(1);  // EV_CURRENT
    elf.push_back(0);  // ELFOSABI_SYSV
    detail::put64(elf, 0);  // padding
    detail::put16(elf, elf_type_rel);
    detail::put16(elf, elf_machine_x86_64);
    detail::put32(elf, 1);              // e_version
    detail::put64(elf, 0);              // e_entry
    detail::put64(elf, 0);              // e_phoff
    detail::put64(elf, off_shdr);       // e_shoff
    detail::put32(elf, 0);              // e_flags
    detail::put16(elf, 64);             // e_ehsize
    detail::put16(elf, 0);              // e_phentsize
    detail::put16(elf, 0);              // e_phnum
    detail::put16(elf, 64);             // e_shentsize
    detail::put16(elf, 8);              // e_shnum
    detail::put16(elf, 7);              // e_shstrndx
    elf.resize(static_cast<std::size_t>(off_text), 0);
    elf.insert(elf.end(), text.begin(), text.end());
    elf.resize(static_cast<std::size_t>(off_rodata), 0);
    elf.insert(elf.end(), rodata.begin(), rodata.end());
    elf.resize(static_cast<std::size_t>(off_data), 0);
    elf.insert(elf.end(), data.begin(), data.end());
    elf.resize(static_cast<std::size_t>(off_rela), 0);
    elf.insert(elf.end(), rela.begin(), rela.end());
    elf.resize(static_cast<std::size_t>(off_symtab), 0);
    elf.insert(elf.end(), symtab.begin(), symtab.end());
    elf.resize(static_cast<std::size_t>(off_strtab), 0);
    elf.insert(elf.end(), strtab.bytes.begin(), strtab.bytes.end());
    elf.resize(static_cast<std::size_t>(off_shstrtab), 0);
    elf.insert(elf.end(), shstrtab.bytes.begin(), shstrtab.bytes.end());
    elf.resize(static_cast<std::size_t>(off_shdr), 0);

    struct SectionHeader {
        std::uint32_t name;
        std::uint32_t type;
        std::uint64_t flags;
        std::uint64_t offset;
        std::uint64_t size;
        std::uint32_t link;
        std::uint32_t info;
        std::uint64_t align;
        std::uint64_t entsize;
    };
    const SectionHeader headers[8] = {
        {0, 0, 0, 0, 0, 0, 0, 0, 0},
        {name_text, sht_progbits, shf_alloc | shf_execinstr, off_text, text.size(), 0, 0, 16, 0},
        {name_rodata, sht_progbits, shf_alloc, off_rodata, rodata.size(), 0, 0, 1, 0},
        {name_data, sht_progbits, shf_alloc | shf_write, off_data, data.size(), 0, 0, 8, 0},
        {name_rela, sht_rela, 0, off_rela, rela.size(), 5, 1, 8, 24},
        {name_symtab, sht_symtab, 0, off_symtab, symtab.size(), 6, 5, 8, 24},
        {name_strtab, sht_strtab, 0, off_strtab, strtab.bytes.size(), 0, 0, 1, 0},
        {name_shstrtab, sht_strtab, 0, off_shstrtab, shstrtab.bytes.size(), 0, 0, 1, 0},
    };
    for (const SectionHeader& header : headers) {
        detail::put32(elf, header.name);
        detail::put32(elf, header.type);
        detail::put64(elf, header.flags);
        detail::put64(elf, 0);  // sh_addr: relocatable objects have no addresses
        detail::put64(elf, header.offset);
        detail::put64(elf, header.size);
        detail::put32(elf, header.link);
        detail::put32(elf, header.info);
        detail::put64(elf, header.align);
        detail::put64(elf, header.entsize);
    }
    image_out.ok = true;
    return image_out;
}

}  // namespace native_object

}  // namespace native_amd64
}  // namespace ccamr
