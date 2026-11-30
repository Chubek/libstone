#pragma once
/// @file ir.hpp
/// @implstring Versioned, target-neutral Lua 5.4 semantic IR. Machine model:
/// **explicitly numbered virtual registers** (not SSA). Each prototype owns a
/// fixed register file `0 .. num_registers-1`; parameters occupy the low
/// registers, named locals get a stable register for their scope, and
/// temporaries are allocated above the live-local high-water mark. Registers
/// may be written more than once, so no dominance analysis is required, but
/// every read must name a register below `num_registers` and every write must
/// name a register below `num_registers`; the verifier additionally rejects
/// reads that are not definitely assigned on some path (a conservative
/// dataflow over the block graph). Constants are pooled per module and
/// referenced by index. Control flow is a graph of blocks; the last
/// instruction of every non-final block is a terminator (`jmp`, `branch`,
/// `return`, `tailcall`, `error`). The textual form produced by
/// `format_module` is canonical, byte-stable and re-parsed by
/// `parse_module`; it is the serialization-independent interchange form.
/// `lower` resolves locals, upvalues, labels and globals (`_ENV`), keeps every
/// source span, and reports structured errors instead of guessing.
///
/// Metatable-aware `method` lowering keeps method calls visible in the IR
/// instead of folding them into a plain `call`; the remaining metatable and
/// coroutine opcodes are verifier-checked but unreachable from source (see
/// docs/ir.md). Optimisation is separate and lives in `ir_verify.hpp` because
/// it is gated by the verifier.
///
/// IR format version: 1 (see docs/ir.md for the compatibility policy).
#include "ast.hpp"
#include "diagnostic.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace ccamr {
namespace ir {

/// On-disk / in-memory format version. Bumped only for incompatible changes;
/// readers reject everything else. See docs/ir.md.
constexpr std::uint16_t kFormatVersion = 1;

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

enum class ConstantKind : std::uint8_t { nil, boolean, integer, floating, string };

/// A pooled literal. Exactly one payload field is meaningful, selected by
/// `kind`; the others are left at their default. This keeps the pool trivially
/// copyable and the binary encoding unambiguous.
struct Constant {
    ConstantKind kind = ConstantKind::nil;
    bool boolean = false;
    std::int64_t integer = 0;
    double floating = 0.0;
    std::string string;

    bool operator==(const Constant& other) const noexcept {
        return kind == other.kind && boolean == other.boolean && integer == other.integer &&
               floating == other.floating && string == other.string;
    }
};

// ---------------------------------------------------------------------------
// Instructions
// ---------------------------------------------------------------------------

/// Opcode inventory. Every opcode's operand layout and semantics are documented
/// in docs/ir.md; `op_info` is the machine-readable copy the verifier and the
/// textual parser use. Do not reorder: numeric values are part of format 1.
enum class Op : std::uint8_t {
    nop,        // -                       no effect
    loadk,      // D K                     D = constants[K]
    loadnil,    // D                       D = nil
    loadbool,   // D I(0|1)                D = bool(I)
    move,       // D R                     D = R
    vararg,     // D N                     D..D+N-1 = next N varargs (N=-1: all)
    // Arithmetic and unary operators (metamethod-capable in the VM).
    add, sub, mul, div, idiv, mod, pow, concat, unm, len, bnot,
    band, bor, bxor, shl, shr,
    // Comparison/equality materialization: D = bool(a OP b).
    eq, ne, lt, le, gt, ge, not_,
    // Table access. `*raw` forms never consult metamethods; plain forms do.
    newtable,   // D Ia Ih                 D = {} (array/hash size hints)
    gettable,   // D R R                   D = t[k]
    getfield,   // D R K(string)           D = t[k]
    getindex,   // D R I                   D = t[I]
    gettableraw, getfieldraw, getindexraw,
    settable,   // R R R                   t[k] = v
    setfield,   // R K(string) R
    setindex,   // R I R
    settableraw, setfieldraw, setindexraw,
    setlist,    // R R (aux=N)             t[I0..] = N values from Rfirst (-1: open)
    // Calls. `Call`: A=result base, B=callee, aux=nargs, C=nresults
    // (-1 = multiple results, keep the call open).
    call, tailcall,
    closure,    // D P                     D = closure of prototype P
    getupval,   // D U                     D = upvalue[U]
    setupval,   // U R                     upvalue[U] = R
    close,      // R                       close to-be-closed/upvalues >= R
    tbc,        // R                       mark R to-be-closed
    error_,     // R                       raise R
    yield,      // R N                     yield N values from R (N=-1: open)
    safepoint,  // U                       GC safepoint; U indexes gc_roots
    // Control flow terminators.
    jmp,        // J                       goto block J
    branch,     // R J J                   if truthy(R) goto J else goto J
    return_,    // R N                     return N values from R (N=-1: open)
    // Metatable and coroutine ops. Values 56..61 are numerically identical to
    // the generated executable vocabulary (`generated_opcodes.hpp`), which
    // reserves exactly these names after `return`; appending them keeps every
    // earlier number stable. `method` is produced by lowering (single-result
    // method calls); the rest are reachable only from a hand-written module
    // because no source construct lowers to them (docs/ir.md explains why).
    method,        // D R K aux=nargs   D = R[K](R, R+1..R+nargs); exactly one result
    mm,            // D R1 R2 aux=event D = metamethod(event, R1, R2)
    mmun,          // D R aux=event     D = metamethod(event, R)
    getmetatable,  // D R               D = raw metatable of R (no metamethod)
    setmetatable,  // R R               raw metatable of the first operand = second
    resume,        // D R c=N aux=nargv D..D+N-1 = resume thread R with N args
    count
};

/// Number of metamethod events in the executable vocabulary. `mm`/`mmun`
/// carry a `ccamr_mm_event` value in `aux`; the verifier bounds it here and
/// `bytecode.hpp` re-checks it against the generated `CCAMR_MM_COUNT`.
/// tests/ir_test.cpp cross-checks this against `MetaEvent` and `CCAMR_MM_COUNT`.
constexpr std::int32_t kMetamethodEventCount = 29;

/// Operand role, used by the verifier/parser. `reg*` are virtual register
/// numbers, `k` a constant index, `imm` a signed immediate, `block` a block id,
/// `upval` an upvalue index, `proto` a prototype index.
enum class Role : std::uint8_t { none, reg_d, reg_r, reg_r2, reg_r3, imm, k, block, block2, upval, proto, nresults };

struct OpInfo {
    const char* name;
    Role a, b, c;
    bool terminator;
    bool writes_regs;  // any register operand is written
};

/// One instruction. `a`, `b`, `c` are the primary operands in the order shown
/// by `op_info`; `aux` is a secondary immediate (argument count, root index,
/// open-result marker) documented per opcode. All operand fields are signed so
/// `-1` can mean "multiple results"; readers must range-check before use.
struct Instr {
    Op op = Op::nop;
    std::int32_t a = 0, b = 0, c = 0, aux = 0;
    Span span;
};

/// Number of results used to request or pass "all values".
constexpr std::int32_t kMulti = -1;

// ---------------------------------------------------------------------------
// Function structure
// ---------------------------------------------------------------------------

enum class UpvalueSource : std::uint8_t { parent_register, parent_upvalue };

/// Upvalue descriptor. `index` is a register in the lexically enclosing
/// prototype or an upvalue index in it, per `source`.
struct Upvalue {
    std::string name;
    UpvalueSource source = UpvalueSource::parent_register;
    std::uint32_t index = 0;
};

/// A GC-visible range of registers rooted at a safepoint.
struct GcRoot {
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

/// A basic block. Blocks are stored in layout order; `id` is the index used by
/// branch/jump operands and must equal the vector position (checked).
struct Block {
    std::uint32_t id = 0;
    /// Non-empty when this block starts at a `::label::`.
    std::string label;
    /// `local_count` when the block was started; used to reject jumps that
    /// enter the scope of a local without initializing it (Lua's goto rule).
    std::uint32_t local_base = 0;
    std::vector<Instr> instructions;
    Span span;
};

/// No lexical parent (the main chunk). Encoded as UINT32_MAX in format 1.
constexpr std::uint32_t kNoParent = 0xffffffffu;

struct Proto {
    std::string name;
    /// Prototype index of the lexically enclosing function, or kNoParent.
    std::uint32_t parent = kNoParent;
    bool vararg = false;
    std::uint32_t num_params = 0;
    std::uint32_t num_registers = 0;
    std::vector<Upvalue> upvalues;
    std::vector<GcRoot> gc_roots;
    std::vector<Block> blocks;
    Span span;
};

struct Module {
    std::uint16_t format_version = kFormatVersion;
    std::string source_name;
    std::vector<Constant> constants;
    std::vector<Proto> protos;
    /// Index of the main chunk prototype; always 0 in format 1.
    std::uint32_t main = 0;
};

inline const OpInfo& op_info(Op op) noexcept {
    static const OpInfo table[] = {
        {"nop", Role::none, Role::none, Role::none, false, false},
        {"loadk", Role::reg_d, Role::k, Role::none, false, true},
        {"loadnil", Role::reg_d, Role::none, Role::none, false, true},
        {"loadbool", Role::reg_d, Role::imm, Role::none, false, true},
        {"move", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"vararg", Role::reg_d, Role::nresults, Role::none, false, true},
        {"add", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"sub", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"mul", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"div", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"idiv", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"mod", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"pow", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"concat", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"unm", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"len", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"bnot", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"band", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"bor", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"bxor", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"shl", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"shr", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"eq", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"ne", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"lt", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"le", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"gt", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"ge", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"not", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"newtable", Role::reg_d, Role::imm, Role::imm, false, true},
        {"gettable", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"getfield", Role::reg_d, Role::reg_r, Role::k, false, true},
        {"getindex", Role::reg_d, Role::reg_r, Role::k, false, true},
        {"gettableraw", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"getfieldraw", Role::reg_d, Role::reg_r, Role::k, false, true},
        {"getindexraw", Role::reg_d, Role::reg_r, Role::k, false, true},
        {"settable", Role::reg_r, Role::reg_r, Role::reg_r, false, false},
        {"setfield", Role::reg_r, Role::k, Role::reg_r, false, false},
        {"setindex", Role::reg_r, Role::k, Role::reg_r, false, false},
        {"settableraw", Role::reg_r, Role::reg_r, Role::reg_r, false, false},
        {"setfieldraw", Role::reg_r, Role::k, Role::reg_r, false, false},
        {"setindexraw", Role::reg_r, Role::k, Role::reg_r, false, false},
        {"setlist", Role::reg_r, Role::reg_r, Role::none, false, false},
        {"call", Role::reg_d, Role::reg_r, Role::nresults, false, true},
        {"tailcall", Role::none, Role::reg_r, Role::none, true, false},
        {"closure", Role::reg_d, Role::proto, Role::none, false, true},
        {"getupval", Role::reg_d, Role::upval, Role::none, false, true},
        {"setupval", Role::upval, Role::reg_r, Role::none, false, false},
        {"close", Role::reg_r, Role::none, Role::none, false, false},
        {"tbc", Role::reg_r, Role::none, Role::none, false, false},
        {"error", Role::reg_r, Role::none, Role::none, true, false},
        {"yield", Role::reg_r, Role::nresults, Role::none, false, false},
        {"safepoint", Role::upval, Role::none, Role::none, false, false},
        {"jmp", Role::block, Role::none, Role::none, true, false},
        {"branch", Role::reg_r, Role::block, Role::block2, true, false},
        {"return", Role::reg_r, Role::nresults, Role::none, true, false},
        {"method", Role::reg_d, Role::reg_r, Role::k, false, true},
        {"mm", Role::reg_d, Role::reg_r, Role::reg_r, false, true},
        {"mmun", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"getmetatable", Role::reg_d, Role::reg_r, Role::none, false, true},
        {"setmetatable", Role::reg_r, Role::reg_r, Role::none, false, false},
        {"resume", Role::reg_d, Role::reg_r, Role::nresults, false, true},
    };
    static_assert(sizeof(table) / sizeof(table[0]) == static_cast<std::size_t>(Op::count),
                  "OpInfo table must list every opcode in enum order");
    const auto index = static_cast<std::size_t>(op);
    return table[index < static_cast<std::size_t>(Op::count) ? index : 0];
}

inline const char* op_name(Op op) noexcept { return op_info(op).name; }

inline bool op_from_name(std::string_view name, Op& out) noexcept {
    for (std::uint8_t i = 0; i < static_cast<std::uint8_t>(Op::count); ++i) {
        if (name == op_info(static_cast<Op>(i)).name) {
            out = static_cast<Op>(i);
            return true;
        }
    }
    return false;
}

inline bool is_terminator(Op op) noexcept { return op_info(op).terminator; }

/// Every write operand register for `instr`, or false when the opcode writes no
/// single explicit register (`newtable` etc. still use `a`). Used by the
/// verifier's definite-assignment pass.
inline bool written_register(const Instr& instr, std::uint32_t& reg) noexcept {
    if (!op_info(instr.op).writes_regs) return false;
    if (instr.a < 0) return false;
    reg = static_cast<std::uint32_t>(instr.a);
    return true;
}

/// True when `instr` uses `b`/`c` as registers.
inline bool operand_is_reg(Role role) noexcept {
    return role == Role::reg_d || role == Role::reg_r || role == Role::reg_r2 || role == Role::reg_r3;
}

}  // namespace ir
}  // namespace ccamr

namespace ccamr {
namespace ir {

// ---------------------------------------------------------------------------
// Canonical textual form
// ---------------------------------------------------------------------------
//
// Grammar (all tokens whitespace-separated, one record per line):
//
//   module <quoted-source-name> main=<index>
//   const <index> nil
//   const <index> boolean <0|1>
//   const <index> integer <decimal>
//   const <index> floating 0x<16 hex digits: IEEE-754 bits>
//   const <index> string <quoted-bytes>
//   proto <index> name=<quoted> parent=<index|none> params=<n> vararg=<0|1> regs=<n>
//   upvalue <i> <quoted-name> <parent_register|parent_upvalue> <index>
//   root <i> <first> <count>
//   block <id> label=<quoted>
//   <op> <a> <b> <c> <aux>
//   endproto
//   endmodule
//
// Every instruction line carries `@bo:bl:bc-be:bl:bc` (begin offset, line,
// column, end offset, line, column). Integers are decimal, floating constants
// are hexadecimal so they round-trip bit-exactly, strings use the Lua-style
// escapes below. The printer emits exactly one canonical spelling, so
// `format_module(parse_module(text)) == text` for canonical text.

namespace text_detail {

inline std::string quote(std::string_view bytes) {
    std::string out = "\"";
    for (char raw : bytes) {
        const unsigned char c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c >= 0x7f) {
                static const char* hex = "0123456789abcdef";
                out += "\\x";
                out += hex[(c >> 4) & 0xf];
                out += hex[c & 0xf];
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
    return out;
}

inline std::string hex64(std::uint64_t v) {
    static const char* digits = "0123456789abcdef";
    std::string out = "0x";
    for (int shift = 60; shift >= 0; shift -= 4)
        out += digits[(v >> shift) & 0xf];
    return out;
}

inline std::string span_text(const Span& span) {
    std::string out = "@";
    out += std::to_string(span.begin.offset) + ":" + std::to_string(span.begin.line) + ":" +
           std::to_string(span.begin.column) + "-" + std::to_string(span.end.offset) + ":" +
           std::to_string(span.end.line) + ":" + std::to_string(span.end.column);
    return out;
}

}  // namespace text_detail

/// Canonical textual form. Deterministic for a given module; no locale input.
inline std::string format_module(const Module& module) {
    std::string out;
    out += "module " + text_detail::quote(module.source_name) + " main=" +
           std::to_string(module.main) + "\n";
    for (std::size_t i = 0; i < module.constants.size(); ++i) {
        const Constant& c = module.constants[i];
        out += "const " + std::to_string(i) + " ";
        switch (c.kind) {
        case ConstantKind::nil: out += "nil"; break;
        case ConstantKind::boolean: out += std::string("boolean ") + (c.boolean ? "1" : "0"); break;
        case ConstantKind::integer: out += "integer " + std::to_string(c.integer); break;
        case ConstantKind::floating: {
            std::uint64_t bits = 0;
            static_assert(sizeof(bits) == sizeof(c.floating), "double must be 64-bit");
            std::memcpy(&bits, &c.floating, sizeof bits);
            out += "floating " + text_detail::hex64(bits);
            break;
        }
        case ConstantKind::string: out += "string " + text_detail::quote(c.string); break;
        }
        out += "\n";
    }
    for (std::size_t p = 0; p < module.protos.size(); ++p) {
        const Proto& proto = module.protos[p];
        out += "proto " + std::to_string(p) + " name=" + text_detail::quote(proto.name) +
               " parent=" + (proto.parent == kNoParent ? std::string("none")
                                                       : std::to_string(proto.parent)) +
               " params=" + std::to_string(proto.num_params) +
               " vararg=" + (proto.vararg ? "1" : "0") +
               " regs=" + std::to_string(proto.num_registers) + "\n";
        for (std::size_t u = 0; u < proto.upvalues.size(); ++u) {
            const Upvalue& up = proto.upvalues[u];
            out += "upvalue " + std::to_string(u) + " " + text_detail::quote(up.name) + " " +
                   (up.source == UpvalueSource::parent_register ? "parent_register"
                                                                : "parent_upvalue") +
                   " " + std::to_string(up.index) + "\n";
        }
        for (std::size_t r = 0; r < proto.gc_roots.size(); ++r) {
            out += "root " + std::to_string(r) + " " +
                   std::to_string(proto.gc_roots[r].first) + " " +
                   std::to_string(proto.gc_roots[r].count) + "\n";
        }
        for (const Block& block : proto.blocks) {
            out += "block " + std::to_string(block.id) + " label=" +
                   text_detail::quote(block.label) + "\n";
            for (const Instr& instr : block.instructions) {
                out += std::string("  ") + op_name(instr.op) + " " + std::to_string(instr.a) +
                       " " + std::to_string(instr.b) + " " + std::to_string(instr.c) + " " +
                       std::to_string(instr.aux) + " " + text_detail::span_text(instr.span) +
                       "\n";
            }
        }
        out += "endproto\n";
    }
    out += "endmodule\n";
    return out;
}

/// Result of `parse_module`. Errors are structured and never throw.
struct TextError {
    std::size_t line = 0;
    std::string message;
};
struct TextParseResult {
    Module module;
    std::vector<TextError> errors;
    bool ok() const noexcept { return errors.empty(); }
};

/// Parse the canonical textual form back into a module. Bounded: at most
/// 1 MiB of text, 100000 lines, 100000 instructions (fixed format-1 limits),
/// every index and count range-checked against the declared structure. Input
/// that is not canonical still parses when it is syntactically valid; the
/// round-trip test compares `format_module` output byte for byte.
inline TextParseResult parse_module(std::string_view text);

}  // namespace ir
}  // namespace ccamr

namespace ccamr {
namespace ir {
namespace text_parse {

inline bool parse_u(std::string_view s, std::uint64_t& out) noexcept {
    if (s.empty()) return false;
    std::uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        if (v > (std::numeric_limits<std::uint64_t>::max() - 9) / 10) return false;
        v = v * 10 + static_cast<std::uint64_t>(c - '0');
    }
    out = v;
    return true;
}

inline bool parse_i32(std::string_view s, std::int32_t& out) noexcept {
    bool neg = false;
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) {
        neg = s[0] == '-';
        s.remove_prefix(1);
    }
    std::uint64_t v = 0;
    if (!parse_u(s, v) || v > 0x7fffffffull) return false;
    out = neg ? -static_cast<std::int32_t>(v) : static_cast<std::int32_t>(v);
    return true;
}

inline bool parse_i64(std::string_view s, std::int64_t& out) noexcept {
    bool neg = false;
    if (!s.empty() && (s[0] == '-' || s[0] == '+')) {
        neg = s[0] == '-';
        s.remove_prefix(1);
    }
    std::uint64_t v = 0;
    if (!parse_u(s, v) || v > 0x7fffffffffffffffull) return false;
    out = neg ? -static_cast<std::int64_t>(v) : static_cast<std::int64_t>(v);
    return true;
}

/// Decode one quoted token (the leading quote is included).
inline bool unquote(std::string_view s, std::string& out) {
    if (s.size() < 2 || s.front() != '"' || s.back() != '"') return false;
    out.clear();
    for (std::size_t i = 1; i + 1 < s.size(); ++i) {
        const char c = s[i];
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i + 1 > s.size()) return false;
        switch (s[i]) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'x': {
            if (i + 2 >= s.size()) return false;
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            const int hi = hex(s[i + 1]), lo = hex(s[i + 2]);
            if (hi < 0 || lo < 0) return false;
            out += static_cast<char>((hi << 4) | lo);
            i += 2;
            break;
        }
        default: return false;
        }
    }
    return true;
}

/// Parse `@bo:bl:bc-be:bl:bc`.
inline bool parse_span(std::string_view token, Span& out) noexcept {
    if (token.empty() || token[0] != '@') return false;
    token.remove_prefix(1);
    std::uint64_t values[6] = {0, 0, 0, 0, 0, 0};
    std::size_t n = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= token.size(); ++i) {
        if (i == token.size() || token[i] == ':' || token[i] == '-') {
            if (n >= 6 || !parse_u(token.substr(start, i - start), values[n])) return false;
            ++n;
            start = i + 1;
        }
    }
    if (n != 6) return false;
    out.begin = {values[0], values[1], values[2]};
    out.end = {values[3], values[4], values[5]};
    return true;
}

inline std::vector<std::string_view> split_ws(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
        if (i >= line.size()) break;
        const std::size_t start = i;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\') ++i;
                ++i;
            }
            if (i < line.size()) ++i;
        } else {
            while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r') ++i;
        }
        fields.push_back(line.substr(start, i - start));
    }
    return fields;
}

/// `key=value` after a fixed prefix.
inline bool option(std::string_view field, std::string_view key, std::string_view& value) {
    if (field.size() <= key.size() + 1 || field.substr(0, key.size()) != key ||
        field[key.size()] != '=')
        return false;
    value = field.substr(key.size() + 1);
    return true;
}

}  // namespace text_parse

inline TextParseResult parse_module(std::string_view text) {
    using namespace text_parse;
    TextParseResult result;
    Module& module = result.module;
    constexpr std::size_t kMaxText = 1024 * 1024;
    constexpr std::size_t kMaxLines = 200000;
    constexpr std::size_t kMaxInstrs = 100000;
    if (text.size() > kMaxText) {
        result.errors.push_back({0, "textual IR exceeds 1 MiB"});
        return result;
    }
    bool saw_module = false, saw_end = false;
    Proto* proto = nullptr;
    Block* block = nullptr;
    std::size_t instruction_count = 0;
    std::size_t line_number = 0;
    const auto fail = [&](std::string message) {
        result.errors.push_back({line_number, std::move(message)});
        return result;
    };
    std::size_t pos = 0;
    while (pos <= text.size()) {
        if (++line_number > kMaxLines) return fail("textual IR exceeds 200000 lines");
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        const std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        const auto fields = split_ws(line);
        if (fields.empty()) continue;
        const std::string_view key = fields[0];
        if (key == "module") {
            if (saw_module || proto != nullptr) return fail("nested or repeated module header");
            if (fields.size() != 3 || !unquote(fields[1], module.source_name))
                return fail("malformed module header");
            std::string_view value;
            std::uint64_t main_index = 0;
            if (!option(fields[2], "main", value) || !parse_u(value, main_index) ||
                main_index > 0xffffffffull)
                return fail("malformed module main= option");
            module.main = static_cast<std::uint32_t>(main_index);
            saw_module = true;
            continue;
        }
        if (!saw_module) return fail("record before module header");
        if (key == "const") {
            if (proto != nullptr) return fail("constant after prototype began");
            std::uint64_t index = 0;
            if (fields.size() < 3 || !parse_u(fields[1], index) || index != module.constants.size())
                return fail("constants must be dense and in order");
            Constant c;
            const std::string_view kind = fields[2];
            if (kind == "nil" && fields.size() == 3) {
                c.kind = ConstantKind::nil;
            } else if (kind == "boolean" && fields.size() == 4 &&
                       (fields[3] == "0" || fields[3] == "1")) {
                c.kind = ConstantKind::boolean;
                c.boolean = fields[3] == "1";
            } else if (kind == "integer" && fields.size() == 4 &&
                       parse_i64(fields[3], c.integer)) {
                c.kind = ConstantKind::integer;
            } else if (kind == "floating" && fields.size() == 4) {
                std::uint64_t bits = 0;
                if (fields[3].size() != 18 || fields[3].substr(0, 2) != "0x")
                    return fail("floating constant must be 0x plus 16 hex digits");
                for (std::size_t k = 2; k < 18; ++k) {
                    const char h = fields[3][k];
                    int digit = -1;
                    if (h >= '0' && h <= '9') digit = h - '0';
                    else if (h >= 'a' && h <= 'f') digit = h - 'a' + 10;
                    if (digit < 0) return fail("bad hex digit in floating constant");
                    bits = (bits << 4) | static_cast<std::uint64_t>(digit);
                }
                std::memcpy(&c.floating, &bits, sizeof bits);
                c.kind = ConstantKind::floating;
            } else if (kind == "string" && fields.size() == 4 &&
                       unquote(fields[3], c.string)) {
                c.kind = ConstantKind::string;
            } else {
                return fail("malformed constant record");
            }
            module.constants.push_back(std::move(c));
            continue;
        }
        if (key == "proto") {
            if (proto != nullptr) return fail("nested prototype header");
            std::uint64_t index = 0;
            if (fields.size() != 7 || !parse_u(fields[1], index) || index != module.protos.size())
                return fail("prototypes must be dense and in order");
            Proto fresh;
            std::string_view value;
            std::uint64_t params = 0, vararg = 0, regs = 0, parent = 0;
            if (!option(fields[2], "name", value) || !unquote(value, fresh.name) ||
                !option(fields[3], "parent", value) ||
                (value == "none" ? (fresh.parent = kNoParent, true)
                                 : (parse_u(value, parent) && parent <= 0xfffffffeull &&
                                    (fresh.parent = static_cast<std::uint32_t>(parent), true))) == false ||
                !option(fields[4], "params", value) || !parse_u(value, params) ||
                !option(fields[5], "vararg", value) || !parse_u(value, vararg) || vararg > 1 ||
                !option(fields[6], "regs", value) || !parse_u(value, regs))
                return fail("malformed prototype header");
            fresh.num_params = static_cast<std::uint32_t>(params);
            fresh.vararg = vararg == 1;
            fresh.num_registers = static_cast<std::uint32_t>(regs);
            module.protos.push_back(std::move(fresh));
            proto = &module.protos.back();
            block = nullptr;
            continue;
        }
        if (key == "endproto") {
            proto = nullptr;
            block = nullptr;
            continue;
        }
        if (key == "endmodule") {
            saw_end = true;
            break;
        }
        if (proto == nullptr) return fail("record outside a prototype");
        if (key == "upvalue") {
            if (block != nullptr) return fail("upvalue after blocks began");
            std::uint64_t index = 0;
            Upvalue up;
            std::uint64_t source_index = 0;
            if (fields.size() != 5 || !parse_u(fields[1], index) || index != proto->upvalues.size() ||
                !unquote(fields[2], up.name) || !parse_u(fields[4], source_index))
                return fail("malformed upvalue record");
            if (fields[3] == "parent_register") up.source = UpvalueSource::parent_register;
            else if (fields[3] == "parent_upvalue") up.source = UpvalueSource::parent_upvalue;
            else return fail("unknown upvalue source");
            up.index = static_cast<std::uint32_t>(source_index);
            proto->upvalues.push_back(std::move(up));
            continue;
        }
        if (key == "root") {
            std::uint64_t index = 0, first = 0, count = 0;
            if (fields.size() != 4 || !parse_u(fields[1], index) || index != proto->gc_roots.size() ||
                !parse_u(fields[2], first) || !parse_u(fields[3], count))
                return fail("malformed root record");
            proto->gc_roots.push_back({static_cast<std::uint32_t>(first),
                                       static_cast<std::uint32_t>(count)});
            continue;
        }
        if (key == "block") {
            std::uint64_t id = 0;
            std::string_view value;
            if (fields.size() != 3 || !parse_u(fields[1], id) || id != proto->blocks.size() ||
                !option(fields[2], "label", value))
                return fail("malformed block header");
            Block fresh;
            fresh.id = static_cast<std::uint32_t>(id);
            if (!unquote(value, fresh.label)) return fail("malformed block label");
            proto->blocks.push_back(std::move(fresh));
            block = &proto->blocks.back();
            continue;
        }
        if (block == nullptr) return fail("instruction outside a block");
        Instr instr;
        if (fields.size() != 6 || !op_from_name(fields[0], instr.op) ||
            !parse_i32(fields[1], instr.a) || !parse_i32(fields[2], instr.b) ||
            !parse_i32(fields[3], instr.c) || !parse_i32(fields[4], instr.aux) ||
            !parse_span(fields[5], instr.span))
            return fail("malformed instruction record");
        if (++instruction_count > kMaxInstrs) return fail("textual IR exceeds 100000 instructions");
        block->instructions.push_back(instr);
    }
    if (!saw_module) return fail("missing module header");
    if (!saw_end) return fail("missing endmodule");
    result.module.format_version = kFormatVersion;
    return result;
}

}  // namespace ir
}  // namespace ccamr

namespace ccamr {
namespace ir {

// ---------------------------------------------------------------------------
// Lowering diagnostics
// ---------------------------------------------------------------------------

enum class LowerErrorKind : std::uint8_t {
    unresolved_name,     // label/goto target or name that cannot be resolved
    const_assignment,    // assignment to a `<const>` local
    break_outside_loop,  // `break` with no enclosing loop
    unsupported,         // constructs this front end cannot represent
    limit,               // Limits exceeded
    internal             // invariant broken while lowering
};

inline const char* lower_error_name(LowerErrorKind kind) noexcept {
    switch (kind) {
    case LowerErrorKind::unresolved_name: return "unresolved_name";
    case LowerErrorKind::const_assignment: return "const_assignment";
    case LowerErrorKind::break_outside_loop: return "break_outside_loop";
    case LowerErrorKind::unsupported: return "unsupported";
    case LowerErrorKind::limit: return "limit";
    case LowerErrorKind::internal: return "internal";
    }
    return "internal";
}

struct LowerError {
    Span span;
    LowerErrorKind kind = LowerErrorKind::internal;
    /// Offending identifier, when the error is name-related.
    std::string name;
    std::string message;
};

struct LowerResult {
    Module module;
    std::vector<LowerError> errors;
    bool ok() const noexcept { return errors.empty(); }
};

namespace lower_detail {

struct LowerAbort {
    LowerError error;
};

struct LocalVar {
    std::string name;
    std::uint32_t reg = 0;
    bool const_ = false;
    bool close = false;
};

struct FuncState {
    Proto proto;
    FuncState* parent = nullptr;
    std::uint32_t proto_index = 0;
    Limits limits;
    std::vector<std::vector<LocalVar>> scopes;
    std::uint32_t local_count = 0;
    std::uint32_t temp_next = 0;
    std::uint32_t max_reg = 0;
    std::vector<std::uint32_t> loop_exits;
    std::vector<std::uint32_t> loop_starts;
    std::unordered_map<std::string, std::uint32_t> labels;
    std::unordered_set<std::string> label_names;
    std::unordered_map<std::string, std::uint32_t> upvalues;
    std::uint32_t current = 0;
    bool terminated = true;
    std::size_t instruction_count = 0;
    std::size_t max_instructions = 0;
    std::size_t max_locals = 0;
};

enum class NameKind : std::uint8_t { local, upvalue, global };

struct NameRef {
    NameKind kind = NameKind::global;
    std::uint32_t index = 0;  // register or upvalue index
};

}  // namespace lower_detail
}  // namespace ir
}  // namespace ccamr

namespace ccamr {
namespace ir {
namespace lower_detail {

// ---------------------------------------------------------------------------
// Lowerer
// ---------------------------------------------------------------------------

class Lowerer {
public:
    Lowerer(Module& module, Limits limits) : module_(module), limits_(limits) {
        module_.format_version = kFormatVersion;
        module_.main = 0;
    }

    static void collect_labels(const ccamr::Block& block,
                               std::unordered_set<std::string>& out) {
        for (const StmtPtr& stmt : block.statements) {
            switch (stmt->kind()) {
            case StmtKind::label: out.insert(stmt->get<LabelStmt>()->name); break;
            case StmtKind::do_: collect_labels(stmt->get<DoStmt>()->body, out); break;
            case StmtKind::while_: collect_labels(stmt->get<WhileStmt>()->body, out); break;
            case StmtKind::repeat: collect_labels(stmt->get<RepeatStmt>()->body, out); break;
            case StmtKind::if_: {
                const IfStmt& node = *stmt->get<IfStmt>();
                for (const IfClause& clause : node.clauses) collect_labels(clause.body, out);
                if (node.else_body) collect_labels(*node.else_body, out);
                break;
            }
            case StmtKind::numeric_for: collect_labels(stmt->get<NumericForStmt>()->body, out); break;
            case StmtKind::generic_for: collect_labels(stmt->get<GenericForStmt>()->body, out); break;
            default: break;
            }
        }
    }

    Module run(const Chunk& chunk) {
        // Prototype 0 is always the main chunk; it is variadic and receives
        // `_ENV` from the host (upvalue 0, documented in docs/ir.md).
        module_.protos.emplace_back();
        FuncState fs;
        fs.limits = limits_;
        fs.proto.name = "main";
        fs.proto.vararg = true;
        fs.proto.span = chunk.span;
        add_env_upvalue(fs, nullptr);
        module_.protos[0] = Proto{};  // reserve the slot; filled by finish()
        enter(fs);
        fs.scopes.emplace_back();
        collect_labels(chunk.body, fs.label_names);
        start_block(new_block(""));
        lower_block_contents(chunk.body);
        pop_scope();
        finish(fs);
        fs.proto.num_registers = fs.max_reg < 1 ? 1 : fs.max_reg;
        if (fs.proto.num_registers > limits_.stack) fail(chunk.span, LowerErrorKind::limit, "",
                                                         "register file exceeds Limits::stack");
        fs.proto.gc_roots.push_back({0, fs.proto.num_registers});
        module_.protos[0] = std::move(fs.proto);
        leave();
        return std::move(module_);
    }

private:
    Module& module_;
    Limits limits_;
    FuncState* fs_ = nullptr;

    [[noreturn]] void fail(Span span, LowerErrorKind kind, std::string name,
                           std::string message) const {
        throw LowerAbort{LowerError{span, kind, std::move(name), std::move(message)}};
    }

    void enter(FuncState& fs) { fs_ = &fs; }
    void leave() { fs_ = nullptr; }

    static void add_env_upvalue(FuncState& fs, const FuncState* parent) {
        Upvalue env;
        env.name = "_ENV";
        env.source = UpvalueSource::parent_upvalue;
        env.index = 0;
        if (parent != nullptr) {
            auto it = parent->upvalues.find("_ENV");
            env.index = it == parent->upvalues.end() ? 0 : it->second;
        }
        fs.upvalues["_ENV"] = 0;
        fs.proto.upvalues.push_back(std::move(env));
    }

    // --- registers and blocks ------------------------------------------------

    std::uint32_t alloc(std::uint32_t count) {
        const std::uint32_t base = fs_->temp_next;
        fs_->temp_next += count;
        if (fs_->temp_next > fs_->max_reg) fs_->max_reg = fs_->temp_next;
        if (fs_->max_reg > limits_.stack) fail(Span{}, LowerErrorKind::limit, "",
                                               "register file exceeds Limits::stack");
        return base;
    }

    std::uint32_t alloc_one() { return alloc(1); }

    void reset_temps() { fs_->temp_next = fs_->local_count; }

    std::uint32_t new_block(std::string label) {
        Block block;
        block.id = static_cast<std::uint32_t>(fs_->proto.blocks.size());
        block.label = std::move(label);
        fs_->proto.blocks.push_back(std::move(block));
        return static_cast<std::uint32_t>(fs_->proto.blocks.size() - 1);
    }

    std::uint32_t label_block(const std::string& name, Span span) {
        auto it = fs_->labels.find(name);
        if (it != fs_->labels.end()) return it->second;
        const std::uint32_t id = new_block(name);
        fs_->labels.emplace(name, id);
        (void)span;
        return id;
    }

    void start_block(std::uint32_t id) {
        fs_->current = id;
        fs_->terminated = false;
        if (id < fs_->proto.blocks.size())
            fs_->proto.blocks[id].local_base = fs_->local_count;
    }

    /// Start an unreachable continuation block when the current one ended.
    void continue_block(Span span) {
        if (!fs_->terminated) return;
        const std::uint32_t id = new_block("");
        start_block(id);
        (void)span;
    }

    void emit_op(Op op, Span span, std::int32_t a, std::int32_t b, std::int32_t c,
                 std::int32_t aux) {
        if (fs_->terminated)
            fail(span, LowerErrorKind::internal, "", "instruction emitted after terminator");
        Instr instr;
        instr.op = op;
        instr.a = a;
        instr.b = b;
        instr.c = c;
        instr.aux = aux;
        instr.span = span;
        if (++fs_->instruction_count > limits_.instructions)
            fail(span, LowerErrorKind::limit, "", "instruction count exceeds Limits::instructions");
        fs_->proto.blocks[fs_->current].instructions.push_back(instr);
    }

    void terminate(Op op, Span span, std::int32_t a, std::int32_t b, std::int32_t c,
                   std::int32_t aux) {
        emit_op(op, span, a, b, c, aux);
        fs_->terminated = true;
    }

    void jump_to(std::uint32_t block, Span span) { terminate(Op::jmp, span, static_cast<std::int32_t>(block), 0, 0, 0); }

    std::uint32_t constant(const Constant& value) {
        for (std::size_t i = 0; i < module_.constants.size(); ++i)
            if (module_.constants[i] == value) return static_cast<std::uint32_t>(i);
        if (module_.constants.size() >= 0x7fffffffull)
            fail(Span{}, LowerErrorKind::limit, "", "constant pool exceeds 2^31-1 entries");
        module_.constants.push_back(value);
        return static_cast<std::uint32_t>(module_.constants.size() - 1);
    }

    std::uint32_t string_constant(const std::string& s) {
        Constant c;
        c.kind = ConstantKind::string;
        c.string = s;
        return constant(c);
    }

    std::uint32_t int_constant(std::int64_t v) {
        Constant c;
        c.kind = ConstantKind::integer;
        c.integer = v;
        return constant(c);
    }

    // --- scopes and names ----------------------------------------------------

    void push_scope() { fs_->scopes.emplace_back(); }

    void pop_scope() {
        if (fs_->scopes.empty()) return;
        auto& scope = fs_->scopes.back();
        for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
            // A terminated block cannot take the close instruction; the VM's
            // return/error unwinding closes every pending to-be-closed slot.
            if (it->close && !fs_->terminated)
                emit_op(Op::close, Span{}, static_cast<std::int32_t>(it->reg), 0, 0, 0);
        }
        fs_->local_count -= static_cast<std::uint32_t>(scope.size());
        fs_->scopes.pop_back();
        reset_temps();
    }

    void add_local(const std::string& name, bool const_, bool close, Span span) {
        if (++fs_->max_locals > limits_.locals)
            fail(span, LowerErrorKind::limit, name, "local count exceeds Limits::locals");
        LocalVar local;
        local.name = name;
        local.reg = fs_->local_count;
        local.const_ = const_;
        local.close = close;
        if (fs_->scopes.empty()) fs_->scopes.emplace_back();
        fs_->scopes.back().push_back(local);
        ++fs_->local_count;
        if (fs_->local_count > fs_->max_reg) fs_->max_reg = fs_->local_count;
        fs_->temp_next = fs_->local_count;
        if (fs_->local_count > limits_.stack)
            fail(span, LowerErrorKind::limit, name, "register file exceeds Limits::stack");
    }

    const LocalVar* find_local(const FuncState& fs, const std::string& name) const {
        for (auto scope = fs.scopes.rbegin(); scope != fs.scopes.rend(); ++scope)
            for (auto local = scope->rbegin(); local != scope->rend(); ++local)
                if (local->name == name) return &*local;
        return nullptr;
    }

    bool resolve_upvalue(FuncState& fs, const std::string& name) {
        if (fs.parent == nullptr) return false;
        FuncState& parent = *fs.parent;
        if (const LocalVar* local = find_local(parent, name)) {
            add_upvalue(fs, name, UpvalueSource::parent_register, local->reg);
            return true;
        }
        auto parent_up = parent.upvalues.find(name);
        if (parent_up != parent.upvalues.end()) {
            add_upvalue(fs, name, UpvalueSource::parent_upvalue, parent_up->second);
            return true;
        }
        if (resolve_upvalue(parent, name)) {
            auto found = parent.upvalues.find(name);
            add_upvalue(fs, name, UpvalueSource::parent_upvalue, found->second);
            return true;
        }
        return false;
    }

    void add_upvalue(FuncState& fs, const std::string& name, UpvalueSource source,
                     std::uint32_t index) {
        if (fs.upvalues.find(name) != fs.upvalues.end()) return;
        if (fs.proto.upvalues.size() >= 256)
            fail(Span{}, LowerErrorKind::limit, name, "upvalue count exceeds Lua's 255 limit");
        fs.upvalues[name] = static_cast<std::uint32_t>(fs.proto.upvalues.size());
        Upvalue up;
        up.name = name;
        up.source = source;
        up.index = index;
        fs.proto.upvalues.push_back(std::move(up));
    }

    NameRef resolve(const std::string& name, Span span) {
        if (const LocalVar* local = find_local(*fs_, name))
            return NameRef{NameKind::local, local->reg};
        if (fs_->parent != nullptr && resolve_upvalue(*fs_, name)) {
            auto found = fs_->upvalues.find(name);
            if (found != fs_->upvalues.end())
                return NameRef{NameKind::upvalue, found->second};
        }
        // Anything not lexically bound is a global: `_ENV.name`.
        if (fs_->upvalues.find("_ENV") == fs_->upvalues.end())
            fail(span, LowerErrorKind::unresolved_name, name,
                 "global name requires an _ENV upvalue that this prototype does not have");
        return NameRef{NameKind::global, 0};
    }

    std::uint32_t env_register() {
        const std::uint32_t reg = alloc_one();
        emit_op(Op::getupval, Span{}, static_cast<std::int32_t>(reg),
                static_cast<std::int32_t>(fs_->upvalues.at("_ENV")), 0, 0);
        return reg;
    }

    void load_name(const NameRef& ref, const std::string& name, Span span, std::uint32_t dst) {
        switch (ref.kind) {
        case NameKind::local:
            if (dst != ref.index)
                emit_op(Op::move, span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(ref.index), 0, 0);
            break;
        case NameKind::upvalue:
            emit_op(Op::getupval, span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(ref.index), 0, 0);
            break;
        case NameKind::global: {
            const std::uint32_t env = env_register();
            emit_op(Op::getfield, span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(env), static_cast<std::int32_t>(string_constant(name)),
                    0);
            break;
        }
        }
    }

    void store_name(const NameRef& ref, const std::string& name, Span span, std::uint32_t src) {
        switch (ref.kind) {
        case NameKind::local:
            if (src != ref.index)
                emit_op(Op::move, span, static_cast<std::int32_t>(ref.index),
                        static_cast<std::int32_t>(src), 0, 0);
            break;
        case NameKind::upvalue:
            emit_op(Op::setupval, span, static_cast<std::int32_t>(ref.index),
                    static_cast<std::int32_t>(src), 0, 0);
            break;
        case NameKind::global: {
            const std::uint32_t env = env_register();
            emit_op(Op::setfield, span, static_cast<std::int32_t>(env),
                    static_cast<std::int32_t>(string_constant(name)),
                    static_cast<std::int32_t>(src), 0);
            break;
        }
        }
    }

    // --- prototypes ----------------------------------------------------------

    std::uint32_t add_proto(const Function& fn, std::string name) {
        FuncState* const saved = fs_;
        const std::uint32_t index = static_cast<std::uint32_t>(module_.protos.size());
        module_.protos.emplace_back();
        FuncState child;
        child.parent = fs_;
        child.limits = limits_;
        child.proto.parent = fs_->proto_index;
        child.proto_index = index;
        child.proto.name = std::move(name);
        child.proto.vararg = fn.vararg;
        child.proto.span = fn.span;
        const FuncState* outer = fs_;
        add_env_upvalue(child, outer);
        enter(child);
        child.scopes.emplace_back();
        collect_labels(fn.body, child.label_names);
        start_block(new_block(""));
        if (fn.method) {
            Span self_span = fn.params_span;
            add_local("self", false, false, self_span);
            child.proto.num_params = 1;
        }
        for (const Param& param : fn.params) add_local(param.name, false, false, param.span);
        child.proto.num_params = child.local_count;
        lower_block_contents(fn.body);
        pop_scope();
        finish(child);
        child.proto.num_registers = child.max_reg < 1 ? 1 : child.max_reg;
        if (child.proto.num_registers > limits_.stack)
            fail(fn.span, LowerErrorKind::limit, "", "register file exceeds Limits::stack");
        child.proto.gc_roots.push_back({0, child.proto.num_registers});
        leave();
        fs_ = saved;
        module_.protos[index] = std::move(child.proto);
        return index;
    }

    /// Emit a fresh block plus `return 0` when the body fell through.
    void finish(FuncState& fs) {
        (void)fs;
        if (!fs_->terminated) {
            terminate(Op::return_, Span{}, 0, 0, 0, 0);
            reset_temps();
        }
    }

    // --- expressions ---------------------------------------------------------

    std::uint32_t eval_expr(const Expr& expr) {
        const std::uint32_t dst = alloc_one();
        eval_expr_to(expr, dst);
        return dst;
    }

    void emit_safepoint(Span span) {
        // Root 0 conservatively covers the whole register file and is installed
        // by add_proto/run, so this is valid for every prototype.
        emit_op(Op::safepoint, span, 0, 0, 0, 0);
    }

    void eval_expr_to(const Expr& expr, std::uint32_t dst) {
        switch (expr.kind()) {
        case ExprKind::nil: emit_op(Op::loadnil, expr.span, static_cast<std::int32_t>(dst), 0, 0, 0); break;
        case ExprKind::boolean: {
            const BoolLit* lit = expr.get<BoolLit>();
            emit_op(Op::loadbool, expr.span, static_cast<std::int32_t>(dst), lit->value ? 1 : 0, 0, 0);
            break;
        }
        case ExprKind::integer: {
            Constant c;
            c.kind = ConstantKind::integer;
            c.integer = expr.get<IntLit>()->value;
            emit_op(Op::loadk, expr.span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(constant(c)), 0, 0);
            break;
        }
        case ExprKind::floating: {
            Constant c;
            c.kind = ConstantKind::floating;
            c.floating = expr.get<FloatLit>()->value;
            emit_op(Op::loadk, expr.span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(constant(c)), 0, 0);
            break;
        }
        case ExprKind::string: {
            const std::string& s = expr.get<StringLit>()->bytes;
            emit_op(Op::loadk, expr.span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(string_constant(s)), 0, 0);
            break;
        }
        case ExprKind::name: {
            const std::string& name = expr.get<NameExpr>()->name;
            load_name(resolve(name, expr.span), name, expr.span, dst);
            break;
        }
        case ExprKind::vararg: {
            // Vararg outside a variadic function is a Lua syntax error; the
            // parser rejects it, so this is defensive only.
            if (!fs_->proto.vararg)
                fail(expr.span, LowerErrorKind::unsupported, "vararg",
                     "cannot use '...' outside a variadic function");
            emit_op(Op::vararg, expr.span, static_cast<std::int32_t>(dst), 1, 0, 0);
            break;
        }
        case ExprKind::paren: {
            const Expr& inner = *expr.get<ParenExpr>()->inner;
            if (inner.kind() == ExprKind::call || inner.kind() == ExprKind::method_call ||
                inner.kind() == ExprKind::vararg) {
                eval_multi(inner, dst, 1);
            } else {
                eval_expr_to(inner, dst);
            }
            break;
        }
        case ExprKind::unary: {
            const UnaryExpr& un = *expr.get<UnaryExpr>();
            const std::uint32_t src = eval_expr(*un.operand);
            Op op = Op::nop;
            switch (un.op) {
            case TokenKind::minus: op = Op::unm; break;
            case TokenKind::hash: op = Op::len; break;
            case TokenKind::tilde: op = Op::bnot; break;
            case TokenKind::kw_not: op = Op::not_; break;
            default: fail(expr.span, LowerErrorKind::unsupported, "", "unknown unary operator");
            }
            emit_op(op, expr.span, static_cast<std::int32_t>(dst), static_cast<std::int32_t>(src), 0, 0);
            break;
        }
        case ExprKind::binary: {
            const BinaryExpr& bin = *expr.get<BinaryExpr>();
            if (bin.op == TokenKind::kw_and || bin.op == TokenKind::kw_or) {
                lower_and_or(bin, expr.span, dst);
                break;
            }
            const std::uint32_t lhs = eval_expr(*bin.lhs);
            const std::uint32_t rhs = eval_expr(*bin.rhs);
            Op op = binary_op(bin.op, expr.span);
            emit_op(op, expr.span, static_cast<std::int32_t>(dst), static_cast<std::int32_t>(lhs),
                    static_cast<std::int32_t>(rhs), 0);
            break;
        }
        case ExprKind::index: {
            const IndexExpr& idx = *expr.get<IndexExpr>();
            const std::uint32_t object = eval_expr(*idx.object);
            if (idx.dot || idx.key->kind() == ExprKind::string) {
                const std::string& key = idx.key->kind() == ExprKind::string
                                             ? idx.key->get<StringLit>()->bytes
                                             : idx.key->get<NameExpr>()->name;
                emit_op(Op::getfield, expr.span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(object),
                        static_cast<std::int32_t>(string_constant(key)), 0);
            } else if (idx.key->kind() == ExprKind::integer) {
                const std::int64_t key = idx.key->get<IntLit>()->value;
                emit_op(Op::getindex, expr.span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(object),
                        static_cast<std::int32_t>(int_constant(key)), 0);
            } else {
                const std::uint32_t key = eval_expr(*idx.key);
                emit_op(Op::gettable, expr.span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(object), static_cast<std::int32_t>(key), 0);
            }
            break;
        }
        case ExprKind::call: {
            int produced = 0;
            emit_call(*expr.get<CallExpr>(), expr.span, dst, 1, produced);
            break;
        }
        case ExprKind::method_call: {
            int produced = 0;
            emit_method_call(*expr.get<MethodCallExpr>(), expr.span, dst, 1, produced);
            break;
        }
        case ExprKind::function: {
            const Function& fn = *expr.get<FunctionExpr>()->function;
            const std::uint32_t index = add_proto(fn, "anonymous");
            emit_op(Op::closure, expr.span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(index), 0, 0);
            break;
        }
        case ExprKind::table: {
            lower_table(*expr.get<TableExpr>(), expr.span, dst);
            break;
        }
        }
    }

    Op binary_op(TokenKind kind, Span span) const {
        switch (kind) {
        case TokenKind::plus: return Op::add;
        case TokenKind::minus: return Op::sub;
        case TokenKind::star: return Op::mul;
        case TokenKind::slash: return Op::div;
        case TokenKind::dslash: return Op::idiv;
        case TokenKind::percent: return Op::mod;
        case TokenKind::caret: return Op::pow;
        case TokenKind::concat: return Op::concat;
        case TokenKind::amp: return Op::band;
        case TokenKind::tilde: return Op::bxor;
        case TokenKind::pipe: return Op::bor;
        case TokenKind::shl: return Op::shl;
        case TokenKind::shr: return Op::shr;
        case TokenKind::eq: return Op::eq;
        case TokenKind::ne: return Op::ne;
        case TokenKind::lt: return Op::lt;
        case TokenKind::le: return Op::le;
        case TokenKind::gt: return Op::gt;
        case TokenKind::ge: return Op::ge;
        default: {
            (void)span;
            throw LowerAbort{LowerError{span, LowerErrorKind::unsupported, "",
                                        "unknown binary operator"}};
        }
        }
    }

    /// `a and b` / `a or b` with Lua's value-preserving short circuit.
    void lower_and_or(const BinaryExpr& bin, Span span, std::uint32_t dst) {
        const std::uint32_t lhs = eval_expr(*bin.lhs);
        const bool is_and = bin.op == TokenKind::kw_and;
        const std::uint32_t rhs_block = new_block("");
        const std::uint32_t keep_block = new_block("");
        const std::uint32_t merge_block = new_block("");
        // and: lhs true -> rhs, else keep. or: lhs true -> keep, else rhs.
        terminate(Op::branch, span, static_cast<std::int32_t>(lhs),
                  static_cast<std::int32_t>(is_and ? rhs_block : keep_block),
                  static_cast<std::int32_t>(is_and ? keep_block : rhs_block), 0);
        if (is_and) {
            start_block(rhs_block);
            eval_expr_to(*bin.rhs, dst);
            jump_to(merge_block, span);
            start_block(keep_block);
        } else {
            start_block(keep_block);
        }
        if (lhs != dst)
            emit_op(Op::move, span, static_cast<std::int32_t>(dst),
                    static_cast<std::int32_t>(lhs), 0, 0);
        jump_to(merge_block, span);
        if (!is_and) {
            start_block(rhs_block);
            eval_expr_to(*bin.rhs, dst);
            jump_to(merge_block, span);
        }
        start_block(merge_block);
    }

    // --- calls and result adjustment ----------------------------------------

    static bool list_ends_multret(const std::vector<ExprPtr>& exprs) {
        if (exprs.empty()) return false;
        const ExprKind kind = exprs.back()->kind();
        return kind == ExprKind::call || kind == ExprKind::method_call ||
               kind == ExprKind::vararg;
    }

    void emit_call(const CallExpr& call, Span span, std::uint32_t result_base, int nresults,
                   int& produced) {
        const std::uint32_t nargs = static_cast<std::uint32_t>(call.args.size());
        const std::uint32_t block = alloc(nargs + 1);
        eval_expr_to(*call.callee, block);
        int got = 0;
        // A trailing call/vararg argument expands to all of its results, so
        // the encoded argument count becomes the open marker.
        const bool open_args = list_ends_multret(call.args);
        eval_list_to(call.args, block + 1, static_cast<int>(nargs), got, open_args);
        emit_safepoint(span);
        emit_op(Op::call, span, static_cast<std::int32_t>(result_base),
                static_cast<std::int32_t>(block), nresults,
                static_cast<std::int32_t>(open_args ? kMulti : static_cast<std::int32_t>(nargs)));
        produced = nresults < 0 ? kMulti : nresults;
    }

    void emit_method_call(const MethodCallExpr& call, Span span, std::uint32_t result_base,
                          int nresults, int& produced) {
        const std::uint32_t nargs = static_cast<std::uint32_t>(call.args.size()) + 1;  // self
        const std::uint32_t block = alloc(nargs + 1);
        if (nresults == 1 && !list_ends_multret(call.args)) {
            // Single-result method call: one metatable-aware `method`
            // instruction (D = result, R = object slot, K = method name,
            // aux = explicit argument count). Self is passed from `R`.
            eval_expr_to(*call.object, block + 1);
            int got = 0;
            eval_list_to(call.args, block + 2, static_cast<int>(nargs) - 1, got, false);
            emit_safepoint(span);
            emit_op(Op::method, span, static_cast<std::int32_t>(result_base),
                    static_cast<std::int32_t>(block + 1),
                    static_cast<std::int32_t>(string_constant(call.method)),
                    static_cast<std::int32_t>(nargs) - 1);
            produced = 1;
            return;
        }
        eval_expr_to(*call.object, block + 1);
        emit_op(Op::getfield, span, static_cast<std::int32_t>(block),
                static_cast<std::int32_t>(block + 1),
                static_cast<std::int32_t>(string_constant(call.method)), 0);
        int got = 0;
        const bool open_args = list_ends_multret(call.args);
        eval_list_to(call.args, block + 2, static_cast<int>(nargs) - 1, got, open_args);
        emit_safepoint(span);
        emit_op(Op::call, span, static_cast<std::int32_t>(result_base),
                static_cast<std::int32_t>(block), nresults,
                static_cast<std::int32_t>(open_args ? kMulti : static_cast<std::int32_t>(nargs)));
        produced = nresults < 0 ? kMulti : nresults;
    }

    /// Evaluate `expr` as a result producer into `base`: `want` results when
    /// `want >= 0`, or all results when `want == kMulti`.
    void eval_multi(const Expr& expr, std::uint32_t base, int want) {
        if (expr.kind() == ExprKind::call) {
            int produced = 0;
            emit_call(*expr.get<CallExpr>(), expr.span, base, want, produced);
            return;
        }
        if (expr.kind() == ExprKind::method_call) {
            int produced = 0;
            emit_method_call(*expr.get<MethodCallExpr>(), expr.span, base, want, produced);
            return;
        }
        if (expr.kind() == ExprKind::vararg) {
            if (!fs_->proto.vararg)
                fail(expr.span, LowerErrorKind::unsupported, "vararg",
                     "cannot use '...' outside a variadic function");
            emit_op(Op::vararg, expr.span, static_cast<std::int32_t>(base), want, 0, 0);
            return;
        }
        eval_expr_to(expr, base);
    }

    /// Adjust an expression list to exactly `want` values starting at `base`.
    /// Extra expressions are still evaluated for their side effects (Lua does
    /// the same); missing values become nil. With `open_last`, a trailing call
    /// or vararg keeps all of its results (`return f()`), otherwise it is
    /// adjusted to the remaining count.
    void eval_list_to(const std::vector<ExprPtr>& exprs, std::uint32_t base, int want,
                      int& produced, bool open_last = false) {
        produced = want;
        const int count = static_cast<int>(exprs.size());
        const auto multi_capable = [](const ExprPtr& expr) {
            return expr->kind() == ExprKind::call || expr->kind() == ExprKind::method_call ||
                   expr->kind() == ExprKind::vararg;
        };
        for (int i = 0; i < count; ++i) {
            const bool last = i == count - 1;
            if (i < want) {
                if (last && open_last && multi_capable(exprs[i])) {
                    eval_multi(*exprs[i], base + static_cast<std::uint32_t>(i), kMulti);
                    produced = kMulti;
                } else if (last && want - i > 1) {
                    eval_multi(*exprs[i], base + static_cast<std::uint32_t>(i), want - i);
                } else {
                    eval_expr_to(*exprs[i], base + static_cast<std::uint32_t>(i));
                }
            } else {
                const std::uint32_t scratch = alloc_one();
                if (last && open_last && multi_capable(exprs[i])) eval_multi(*exprs[i], scratch, kMulti);
                else eval_expr_to(*exprs[i], scratch);
            }
        }
        // A trailing call/vararg producer already delivered every remaining
        // result (filling missing slots with nil); padding after it would
        // overwrite real results.
        int pad_from = count;
        if (count > 0 && multi_capable(exprs.back())) pad_from = want;
        for (int i = pad_from; i < want; ++i)
            emit_op(Op::loadnil, Span{}, static_cast<std::int32_t>(base) + i, 0, 0, 0);
    }

    // --- table constructors --------------------------------------------------

    void lower_table(const TableExpr& table, Span span, std::uint32_t dst) {
        const std::int32_t array_hint = static_cast<std::int32_t>(table.fields.size());
        emit_op(Op::newtable, span, static_cast<std::int32_t>(dst), array_hint, 0, 0);
        std::int64_t array_index = 1;
        for (std::size_t i = 0; i < table.fields.size(); ++i) {
            const TableField& field = table.fields[i];
            const bool last = i + 1 == table.fields.size();
            if (field.kind == TableFieldKind::array) {
                if (last && (field.value->kind() == ExprKind::call ||
                             field.value->kind() == ExprKind::method_call ||
                             field.value->kind() == ExprKind::vararg)) {
                    const std::uint32_t base = alloc_one();
                    eval_multi(*field.value, base, kMulti);
                    emit_op(Op::setlist, field.span, static_cast<std::int32_t>(dst),
                            static_cast<std::int32_t>(base),
                            static_cast<std::int32_t>(array_index), kMulti);
                } else {
                    const std::uint32_t value = eval_expr(*field.value);
                    emit_op(Op::setindexraw, field.span, static_cast<std::int32_t>(dst),
                            static_cast<std::int32_t>(int_constant(array_index)),
                            static_cast<std::int32_t>(value), 0);
                }
                ++array_index;
            } else if (field.kind == TableFieldKind::named) {
                const std::uint32_t value = eval_expr(*field.value);
                emit_op(Op::setfieldraw, field.span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(string_constant(field.name)),
                        static_cast<std::int32_t>(value), 0);
            } else {
                const std::uint32_t key = eval_expr(*field.key);
                const std::uint32_t value = eval_expr(*field.value);
                emit_op(Op::settableraw, field.span, static_cast<std::int32_t>(dst),
                        static_cast<std::int32_t>(key), static_cast<std::int32_t>(value), 0);
            }
        }
    }

    // --- statements ----------------------------------------------------------

    void lower_block(const ccamr::Block& block) {
        push_scope();
        lower_block_contents(block);
        pop_scope();
    }

    void lower_block_contents(const ccamr::Block& block) {
        for (const StmtPtr& stmt : block.statements) lower_stmt(*stmt);
    }

    void lower_stmt(const Stmt& stmt) {
        switch (stmt.kind()) {
        case StmtKind::empty: break;
        case StmtKind::local: lower_local(*stmt.get<LocalStmt>(), stmt.span); break;
        case StmtKind::assign: lower_assign(*stmt.get<AssignStmt>(), stmt.span); break;
        case StmtKind::call: lower_call_stmt(*stmt.get<CallStmt>(), stmt.span); break;
        case StmtKind::do_: lower_block(stmt.get<DoStmt>()->body); break;
        case StmtKind::while_: lower_while(*stmt.get<WhileStmt>(), stmt.span); break;
        case StmtKind::repeat: lower_repeat(*stmt.get<RepeatStmt>(), stmt.span); break;
        case StmtKind::if_: lower_if(*stmt.get<IfStmt>(), stmt.span); break;
        case StmtKind::numeric_for: lower_numeric_for(*stmt.get<NumericForStmt>(), stmt.span); break;
        case StmtKind::generic_for: lower_generic_for(*stmt.get<GenericForStmt>(), stmt.span); break;
        case StmtKind::function_decl: lower_function_decl(*stmt.get<FunctionDeclStmt>(), stmt.span); break;
        case StmtKind::local_function: lower_local_function(*stmt.get<LocalFunctionStmt>(), stmt.span); break;
        case StmtKind::goto_: lower_goto(*stmt.get<GotoStmt>(), stmt.span); break;
        case StmtKind::label: lower_label(*stmt.get<LabelStmt>(), stmt.span); break;
        case StmtKind::break_: lower_break(stmt.span); break;
        case StmtKind::return_: lower_return(*stmt.get<ReturnStmt>(), stmt.span); break;
        }
        reset_temps();
    }

    void lower_local(const LocalStmt& local, Span span) {
        continue_block(span);
        const std::uint32_t count = static_cast<std::uint32_t>(local.names.size());
        const std::uint32_t base = alloc(count);
        int produced = 0;
        eval_list_to(local.values, base, static_cast<int>(count), produced);
        for (std::uint32_t i = 0; i < count; ++i) {
            const LocalDecl& decl = local.names[i];
            add_local(decl.name, decl.attr == LocalAttr::const_, decl.attr == LocalAttr::close,
                      decl.span);
            const std::uint32_t target = fs_->local_count - 1;
            if (target != base + i)
                emit_op(Op::move, decl.span, static_cast<std::int32_t>(target),
                        static_cast<std::int32_t>(base + i), 0, 0);
            if (decl.attr == LocalAttr::close)
                emit_op(Op::tbc, decl.span, static_cast<std::int32_t>(target), 0, 0, 0);
        }
    }

    struct StoreTarget {
        bool is_index = false;
        NameRef name;
        std::string name_text;
        std::uint32_t table = 0;
        std::uint32_t key_register = 0;
        std::uint32_t key_constant = 0;
        Op index_op = Op::settable;
        Span span;
    };

    void lower_assign(const AssignStmt& assign, Span span) {
        continue_block(span);
        std::vector<StoreTarget> targets;
        targets.reserve(assign.targets.size());
        for (const ExprPtr& target : assign.targets) {
            StoreTarget store;
            store.span = target->span;
            if (target->kind() == ExprKind::name) {
                const std::string& name = target->get<NameExpr>()->name;
                const LocalVar* local = find_local(*fs_, name);
                if (local != nullptr && local->const_)
                    fail(target->span, LowerErrorKind::const_assignment, name,
                         "attempt to assign to const variable '" + name + "'");
                store.name = resolve(name, target->span);
                store.name_text = name;
            } else if (target->kind() == ExprKind::index) {
                const IndexExpr& idx = *target->get<IndexExpr>();
                store.is_index = true;
                store.table = eval_expr(*idx.object);
                if (idx.dot || idx.key->kind() == ExprKind::string) {
                    const std::string& key = idx.key->kind() == ExprKind::string
                                                 ? idx.key->get<StringLit>()->bytes
                                                 : idx.key->get<NameExpr>()->name;
                    store.key_constant = string_constant(key);
                    store.index_op = Op::setfield;
                } else if (idx.key->kind() == ExprKind::integer) {
                    store.key_constant = int_constant(idx.key->get<IntLit>()->value);
                    store.index_op = Op::setindex;
                } else {
                    store.key_register = eval_expr(*idx.key);
                    store.index_op = Op::settable;
                }
            } else {
                fail(target->span, LowerErrorKind::unsupported, "",
                     "assignment target is neither a name nor an index");
            }
            targets.push_back(std::move(store));
        }
        const std::uint32_t count = static_cast<std::uint32_t>(targets.size());
        const std::uint32_t base = alloc(count);
        int produced = 0;
        eval_list_to(assign.values, base, static_cast<int>(count), produced);
        for (std::size_t i = targets.size(); i-- > 0;) {
            const StoreTarget& store = targets[i];
            const std::uint32_t value = base + static_cast<std::uint32_t>(i);
            if (!store.is_index) {
                store_name(store.name, store.name_text, store.span, value);
            } else if (store.index_op == Op::settable) {
                emit_op(Op::settable, store.span, static_cast<std::int32_t>(store.table),
                        static_cast<std::int32_t>(store.key_register),
                        static_cast<std::int32_t>(value), 0);
            } else {
                emit_op(store.index_op, store.span, static_cast<std::int32_t>(store.table),
                        static_cast<std::int32_t>(store.key_constant),
                        static_cast<std::int32_t>(value), 0);
            }
        }
    }

    void lower_call_stmt(const CallStmt& call, Span span) {
        continue_block(span);
        const std::uint32_t sink = alloc_one();
        int produced = 0;
        if (call.call->kind() == ExprKind::call)
            emit_call(*call.call->get<CallExpr>(), call.call->span, sink, 0, produced);
        else if (call.call->kind() == ExprKind::method_call)
            emit_method_call(*call.call->get<MethodCallExpr>(), call.call->span, sink, 0, produced);
        else
            fail(span, LowerErrorKind::unsupported, "", "call statement without a call expression");
    }

    void lower_if(const IfStmt& stmt, Span span) {
        continue_block(span);
        bool open_merge = false;
        std::uint32_t merge = 0;
        const auto ensure_merge = [&]() -> std::uint32_t {
            if (!open_merge) {
                merge = new_block("");
                open_merge = true;
            }
            return merge;
        };
        std::uint32_t next = 0;
        for (std::size_t i = 0; i < stmt.clauses.size(); ++i) {
            const IfClause& clause = stmt.clauses[i];
            const std::uint32_t body = new_block("");
            next = new_block("");
            const std::uint32_t cond = eval_expr(*clause.cond);
            terminate(Op::branch, clause.span, static_cast<std::int32_t>(cond),
                      static_cast<std::int32_t>(body), static_cast<std::int32_t>(next), 0);
            start_block(body);
            lower_block(clause.body);
            if (!fs_->terminated) jump_to(ensure_merge(), clause.span);
            start_block(next);
        }
        if (stmt.else_body) {
            lower_block(*stmt.else_body);
        }
        if (!fs_->terminated) {
            if (open_merge) jump_to(merge, span);
        }
        if (open_merge) start_block(merge);
    }

    void lower_while(const WhileStmt& stmt, Span span) {
        continue_block(span);
        const std::uint32_t cond = new_block("");
        const std::uint32_t body = new_block("");
        const std::uint32_t exit = new_block("");
        jump_to(cond, span);
        start_block(cond);
        emit_safepoint(stmt.cond->span);
        const std::uint32_t value = eval_expr(*stmt.cond);
        terminate(Op::branch, stmt.cond->span, static_cast<std::int32_t>(value),
                  static_cast<std::int32_t>(body), static_cast<std::int32_t>(exit), 0);
        start_block(body);
        fs_->loop_exits.push_back(exit);
        fs_->loop_starts.push_back(cond);
        lower_block(stmt.body);
        fs_->loop_exits.pop_back();
        fs_->loop_starts.pop_back();
        if (!fs_->terminated) jump_to(cond, span);
        start_block(exit);
    }

    void lower_repeat(const RepeatStmt& stmt, Span span) {
        continue_block(span);
        const std::uint32_t body = new_block("");
        const std::uint32_t cond = new_block("");
        const std::uint32_t exit = new_block("");
        jump_to(body, span);
        start_block(body);
        fs_->loop_exits.push_back(exit);
        fs_->loop_starts.push_back(cond);
        // The condition is inside the body's scope in Lua (`repeat ... until x`
        // can see the body locals), so the scope is popped after it is lowered.
        push_scope();
        lower_block_contents(stmt.body);
        if (!fs_->terminated) {
            jump_to(cond, span);
            start_block(cond);
            emit_safepoint(stmt.cond->span);
            const std::uint32_t value = eval_expr(*stmt.cond);
            pop_scope();
            terminate(Op::branch, stmt.cond->span, static_cast<std::int32_t>(value),
                      static_cast<std::int32_t>(exit), static_cast<std::int32_t>(body), 0);
        } else {
            pop_scope();
        }
        fs_->loop_exits.pop_back();
        fs_->loop_starts.pop_back();
        start_block(exit);
    }

    void lower_numeric_for(const NumericForStmt& stmt, Span span) {
        continue_block(span);
        const std::uint32_t init = eval_expr(*stmt.init);
        const std::uint32_t limit = eval_expr(*stmt.limit);
        std::uint32_t step = 0;
        if (stmt.step) {
            step = eval_expr(*stmt.step);
        } else {
            step = alloc_one();
            emit_op(Op::loadk, span, static_cast<std::int32_t>(step),
                    static_cast<std::int32_t>(int_constant(1)), 0, 0);
        }
        push_scope();
        add_local("(for init)", false, false, stmt.var_span);
        const std::uint32_t r_init = fs_->local_count - 1;
        add_local("(for limit)", false, false, stmt.var_span);
        const std::uint32_t r_limit = fs_->local_count - 1;
        add_local("(for step)", false, false, stmt.var_span);
        const std::uint32_t r_step = fs_->local_count - 1;
        // Lua keeps the loop control separate from the visible variable, so
        // assigning to the variable inside the body cannot disturb iteration.
        add_local("(for control)", false, false, stmt.var_span);
        const std::uint32_t r_control = fs_->local_count - 1;
        add_local(stmt.var, false, false, stmt.var_span);
        const std::uint32_t r_var = fs_->local_count - 1;
        emit_op(Op::move, span, static_cast<std::int32_t>(r_init),
                static_cast<std::int32_t>(init), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_limit),
                static_cast<std::int32_t>(limit), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_step),
                static_cast<std::int32_t>(step), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_control),
                static_cast<std::int32_t>(init), 0, 0);
        const std::uint32_t cond = new_block("");
        const std::uint32_t positive = new_block("");
        const std::uint32_t negative = new_block("");
        const std::uint32_t body = new_block("");
        const std::uint32_t exit = new_block("");
        jump_to(cond, span);
        start_block(cond);
        emit_safepoint(span);
        const std::uint32_t zero = alloc_one();
        emit_op(Op::loadk, span, static_cast<std::int32_t>(zero),
                static_cast<std::int32_t>(int_constant(0)), 0, 0);
        const std::uint32_t negative_step = alloc_one();
        emit_op(Op::lt, span, static_cast<std::int32_t>(negative_step),
                static_cast<std::int32_t>(r_step), static_cast<std::int32_t>(zero), 0);
        terminate(Op::branch, span, static_cast<std::int32_t>(negative_step),
                  static_cast<std::int32_t>(negative), static_cast<std::int32_t>(positive), 0);
        start_block(positive);
        const std::uint32_t in_range = alloc_one();
        emit_op(Op::le, span, static_cast<std::int32_t>(in_range),
                static_cast<std::int32_t>(r_control), static_cast<std::int32_t>(r_limit), 0);
        terminate(Op::branch, span, static_cast<std::int32_t>(in_range),
                  static_cast<std::int32_t>(body), static_cast<std::int32_t>(exit), 0);
        start_block(negative);
        emit_op(Op::ge, span, static_cast<std::int32_t>(in_range),
                static_cast<std::int32_t>(r_control), static_cast<std::int32_t>(r_limit), 0);
        terminate(Op::branch, span, static_cast<std::int32_t>(in_range),
                  static_cast<std::int32_t>(body), static_cast<std::int32_t>(exit), 0);
        start_block(body);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_var),
                static_cast<std::int32_t>(r_control), 0, 0);
        fs_->loop_exits.push_back(exit);
        fs_->loop_starts.push_back(cond);
        lower_block(stmt.body);
        fs_->loop_exits.pop_back();
        fs_->loop_starts.pop_back();
        if (!fs_->terminated) {
            emit_op(Op::add, span, static_cast<std::int32_t>(r_control),
                    static_cast<std::int32_t>(r_control), static_cast<std::int32_t>(r_step), 0);
            jump_to(cond, span);
        }
        start_block(exit);
        pop_scope();
    }

    void lower_generic_for(const GenericForStmt& stmt, Span span) {
        continue_block(span);
        const std::uint32_t count = static_cast<std::uint32_t>(stmt.names.size());
        const std::uint32_t values = alloc(4);
        int produced = 0;
        eval_list_to(stmt.values, values, 4, produced);
        push_scope();
        add_local("(for f)", false, false, span);
        const std::uint32_t r_f = fs_->local_count - 1;
        add_local("(for s)", false, false, span);
        const std::uint32_t r_s = fs_->local_count - 1;
        add_local("(for control)", false, false, span);
        const std::uint32_t r_control = fs_->local_count - 1;
        add_local("(for close)", false, true, span);
        const std::uint32_t r_close = fs_->local_count - 1;
        emit_op(Op::move, span, static_cast<std::int32_t>(r_f),
                static_cast<std::int32_t>(values), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_s),
                static_cast<std::int32_t>(values + 1), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_control),
                static_cast<std::int32_t>(values + 2), 0, 0);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_close),
                static_cast<std::int32_t>(values + 3), 0, 0);
        emit_op(Op::tbc, span, static_cast<std::int32_t>(r_close), 0, 0, 0);
        for (const LocalDecl& decl : stmt.names) add_local(decl.name, false, false, decl.span);
        const std::uint32_t first_var = r_close + 1;
        const std::uint32_t loop = new_block("");
        const std::uint32_t body = new_block("");
        const std::uint32_t exit = new_block("");
        jump_to(loop, span);
        start_block(loop);
        emit_safepoint(span);
        emit_op(Op::call, span, static_cast<std::int32_t>(first_var),
                static_cast<std::int32_t>(r_f), static_cast<std::int32_t>(count), 2);
        const std::uint32_t has_value = alloc_one();
        emit_op(Op::not_, span, static_cast<std::int32_t>(has_value),
                static_cast<std::int32_t>(first_var), 0, 0);
        // `not first` is falsy exactly when the first result is truthy.
        const std::uint32_t invalid = alloc_one();
        emit_op(Op::not_, span, static_cast<std::int32_t>(invalid),
                static_cast<std::int32_t>(has_value), 0, 0);
        terminate(Op::branch, span, static_cast<std::int32_t>(invalid),
                  static_cast<std::int32_t>(body), static_cast<std::int32_t>(exit), 0);
        start_block(body);
        emit_op(Op::move, span, static_cast<std::int32_t>(r_control),
                static_cast<std::int32_t>(first_var), 0, 0);
        fs_->loop_exits.push_back(exit);
        fs_->loop_starts.push_back(loop);
        lower_block(stmt.body);
        fs_->loop_exits.pop_back();
        fs_->loop_starts.pop_back();
        if (!fs_->terminated) jump_to(loop, span);
        start_block(exit);
        pop_scope();
    }

    void lower_goto(const GotoStmt& stmt, Span span) {
        if (fs_->label_names.find(stmt.label) == fs_->label_names.end())
            fail(stmt.label_span, LowerErrorKind::unresolved_name, stmt.label,
                 "no visible label '" + stmt.label + "'");
        continue_block(span);
        const std::uint32_t target = label_block(stmt.label, stmt.label_span);
        // aux=1 marks a source-level `goto` so the verifier can apply Lua's
        // jump-into-local-scope rule; compiler-generated jumps use aux=0.
        terminate(Op::jmp, span, static_cast<std::int32_t>(target), 0,
                  static_cast<std::int32_t>(fs_->local_count), 1);
    }

    void lower_label(const LabelStmt& stmt, Span span) {
        const std::uint32_t target = label_block(stmt.name, span);
        if (!fs_->terminated) jump_to(target, span);
        start_block(target);
    }

    void lower_break(Span span) {
        if (fs_->loop_exits.empty())
            fail(span, LowerErrorKind::break_outside_loop, "break", "break outside a loop");
        continue_block(span);
        jump_to(fs_->loop_exits.back(), span);
    }

    void lower_return(const ReturnStmt& stmt, Span span) {
        continue_block(span);
        const std::uint32_t count = static_cast<std::uint32_t>(stmt.values.size());
        const std::uint32_t base = count == 0 ? 0 : alloc(count);
        int produced = static_cast<int>(count);
        eval_list_to(stmt.values, base, static_cast<int>(count), produced, true);
        terminate(Op::return_, span, static_cast<std::int32_t>(base), produced, 0, 0);
    }

    void lower_local_function(const LocalFunctionStmt& stmt, Span span) {
        continue_block(span);
        add_local(stmt.name, false, false, stmt.name_span);
        const std::uint32_t target = fs_->local_count - 1;
        const std::uint32_t proto = add_proto(*stmt.function, stmt.name);
        emit_op(Op::closure, span, static_cast<std::int32_t>(target),
                static_cast<std::int32_t>(proto), 0, 0);
    }

    void lower_function_decl(const FunctionDeclStmt& stmt, Span span) {
        continue_block(span);
        std::string name;
        for (std::size_t i = 0; i < stmt.path.size(); ++i) {
            if (i != 0) name += '.';
            name += stmt.path[i];
        }
        if (stmt.has_method) name += ":" + stmt.method;
        const std::uint32_t proto = add_proto(*stmt.function, name);
        if (stmt.path.size() == 1) {
            const std::string& base_name = stmt.path.front();
            if (!stmt.has_method) {
                const LocalVar* local = find_local(*fs_, base_name);
                if (local != nullptr && local->const_)
                    fail(span, LowerErrorKind::const_assignment, base_name,
                         "attempt to assign to const variable '" + base_name + "'");
                const std::uint32_t value = alloc_one();
                emit_op(Op::closure, span, static_cast<std::int32_t>(value),
                        static_cast<std::int32_t>(proto), 0, 0);
                store_name(resolve(base_name, span), base_name, span, value);
                return;
            }
        }
        // Object path: resolve path[0], then walk the intermediate fields.
        const std::uint32_t object = alloc_one();
        load_name(resolve(stmt.path.front(), stmt.path_spans.front()), stmt.path.front(),
                  stmt.path_spans.front(), object);
        const std::size_t intermediates = stmt.has_method ? stmt.path.size() - 1
                                                          : stmt.path.size() - 2;
        for (std::size_t i = 1; i <= intermediates; ++i) {
            // Read the old object and overwrite the register with the field:
            // instruction semantics read every operand before writing `a`.
            emit_op(Op::getfield, stmt.path_spans[i], static_cast<std::int32_t>(object),
                    static_cast<std::int32_t>(object),
                    static_cast<std::int32_t>(string_constant(stmt.path[i])), 0);
        }
        const std::uint32_t value = alloc_one();
        emit_op(Op::closure, span, static_cast<std::int32_t>(value),
                static_cast<std::int32_t>(proto), 0, 0);
        const std::string& field = stmt.has_method ? stmt.method : stmt.path.back();
        emit_op(Op::setfield, span, static_cast<std::int32_t>(object),
                static_cast<std::int32_t>(string_constant(field)),
                static_cast<std::int32_t>(value), 0);
    }
};

}  // namespace lower_detail

/// Structured lowering: never throws for Lua-level problems; returns every
/// diagnostic collected before the first unrecoverable error.
inline LowerResult lower_checked(const Chunk& chunk, const Limits& limits = {}) {
    LowerResult result;
    try {
        lower_detail::Lowerer lowerer(result.module, limits);
        result.module = lowerer.run(chunk);
    } catch (const lower_detail::LowerAbort& abort) {
        result.errors.push_back(abort.error);
    } catch (const std::exception& error) {
        LowerError diag;
        diag.kind = LowerErrorKind::internal;
        diag.message = error.what();
        result.errors.push_back(std::move(diag));
    }
    return result;
}

/// Throwing entry point frozen by docs/CONTRACT.md. Raises the first structured
/// diagnostic as an `ErrorCategory::syntax` error.
inline Module lower(const Chunk& chunk, const Limits& limits = {}) {
    LowerResult result = lower_checked(chunk, limits);
    if (!result.ok()) {
        const LowerError& first = result.errors.front();
        throw Error(first.span, first.message, ErrorCategory::syntax);
    }
    return std::move(result.module);
}

}  // namespace ir
}  // namespace ccamr
