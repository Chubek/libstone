#pragma once
/// @file ir_verify.hpp
/// @implstring Bounds-checked verifier for the format-1 semantic IR. It is a
/// pure function of a `Module` plus `Limits`: no global state, no allocation
/// that is not returned in the report, no exceptions unless the caller asks for
/// the throwing wrapper. Diagnostics carry a stable rule id, severity, span and
/// message; the report preserves a deterministic traversal order (module
/// structure, then prototypes in index order, then blocks/instructions in
/// index order, then the whole-module dataflow results). Warnings do not make
/// `ok()` false; errors do. The verifier never trusts operand fields: every
/// register, constant, block, prototype, upvalue and count is range checked
/// before use, so it is safe on hostile or corrupted modules.
///
/// The same header also provides `optimize(Module&, const Limits&)`, the
/// verifier-gated optimisation pass (block-local constant folding of pure
/// number/bit-vector ops plus dead-store elimination) and `OptimizeStats`. It
/// needs the verifier, which is why it lives here rather than in `ir.hpp`; it
/// commits its result only after re-verifying it, so optimised modules keep
/// every format-1 invariant.
#include "diagnostic.hpp"
#include "ir.hpp"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace ccamr {
namespace ir {

enum class Severity : std::uint8_t { error, warning };

/// One verifier rule. Values are stable identifiers used by tests and by the
/// serialization loader; do not renumber.
enum class VerifyRule : std::uint8_t {
    version,
    structure,
    block_id,
    terminator,
    unreachable,
    register_bounds,
    constant_bounds,
    constant_typing,
    block_bounds,
    proto_bounds,
    upvalue_bounds,
    upvalue_legality,
    arity,
    vararg_legality,
    goto_scope,
    multret_context,
    safepoint_root,
    definite_assignment,
    size_limit
};

inline const char* verify_rule_name(VerifyRule rule) noexcept {
    switch (rule) {
    case VerifyRule::version: return "version";
    case VerifyRule::structure: return "structure";
    case VerifyRule::block_id: return "block_id";
    case VerifyRule::terminator: return "terminator";
    case VerifyRule::unreachable: return "unreachable";
    case VerifyRule::register_bounds: return "register_bounds";
    case VerifyRule::constant_bounds: return "constant_bounds";
    case VerifyRule::constant_typing: return "constant_typing";
    case VerifyRule::block_bounds: return "block_bounds";
    case VerifyRule::proto_bounds: return "proto_bounds";
    case VerifyRule::upvalue_bounds: return "upvalue_bounds";
    case VerifyRule::upvalue_legality: return "upvalue_legality";
    case VerifyRule::arity: return "arity";
    case VerifyRule::vararg_legality: return "vararg_legality";
    case VerifyRule::goto_scope: return "goto_scope";
    case VerifyRule::multret_context: return "multret_context";
    case VerifyRule::safepoint_root: return "safepoint_root";
    case VerifyRule::definite_assignment: return "definite_assignment";
    case VerifyRule::size_limit: return "size_limit";
    }
    return "structure";
}

struct VerifyDiagnostic {
    Severity severity = Severity::error;
    VerifyRule rule = VerifyRule::structure;
    /// Prototype/block context; `proto` is UINT32_MAX for module-level issues.
    std::uint32_t proto = 0xffffffffu;
    std::uint32_t block = 0xffffffffu;
    Span span;
    std::string message;
};

struct VerifyReport {
    std::vector<VerifyDiagnostic> diagnostics;
    bool ok() const noexcept {
        for (const VerifyDiagnostic& diagnostic : diagnostics)
            if (diagnostic.severity == Severity::error) return false;
        return true;
    }
    std::size_t error_count() const noexcept {
        std::size_t count = 0;
        for (const VerifyDiagnostic& diagnostic : diagnostics)
            if (diagnostic.severity == Severity::error) ++count;
        return count;
    }
};

namespace verify_detail {

inline void add(VerifyReport& report, Severity severity, VerifyRule rule, std::uint32_t proto,
                std::uint32_t block, Span span, std::string message) {
    report.diagnostics.push_back(
        VerifyDiagnostic{severity, rule, proto, block, span, std::move(message)});
}

inline bool in_range(std::int64_t value, std::uint32_t limit) noexcept {
    return value >= 0 && static_cast<std::uint64_t>(value) < limit;
}

}  // namespace verify_detail

/// Verify one module. The default Limits match `Limits{}`; callers may pass a
/// tighter policy. Never throws for malformed input.
inline VerifyReport verify(const Module& module, const Limits& limits = {});

/// Throwing wrapper: raises `ErrorCategory::internal` when the report has
/// errors. The message names the first failing rule.
inline void verify_or_throw(const Module& module, const Limits& limits = {});

}  // namespace ir
}  // namespace ccamr

namespace ccamr {
namespace ir {

inline VerifyReport verify(const Module& module, const Limits& limits) {
    using namespace verify_detail;
    VerifyReport report;
    constexpr std::uint32_t kNone = 0xffffffffu;

    if (module.format_version != kFormatVersion)
        add(report, Severity::error, VerifyRule::version, kNone, kNone, Span{},
            "unsupported IR format version " + std::to_string(module.format_version) +
                " (expected " + std::to_string(kFormatVersion) + ")");
    if (module.protos.empty()) {
        add(report, Severity::error, VerifyRule::structure, kNone, kNone, Span{},
            "module has no prototypes");
        return report;
    }
    if (module.main != 0)
        add(report, Severity::error, VerifyRule::structure, kNone, kNone, Span{},
            "module main prototype index must be zero in format 1");
    if (module.constants.size() > limits.tokens)
        add(report, Severity::error, VerifyRule::size_limit, kNone, kNone, Span{},
            "constant pool exceeds Limits::tokens");
    else {
        for (const Constant& constant : module.constants)
            if (constant.kind > ConstantKind::string)
                add(report, Severity::error, VerifyRule::constant_typing, kNone, kNone, Span{},
                    "unknown constant kind in pool");
    }

    auto diagnostic_bytes_left = diagnostic_detail::operand_name_budget(limits);
    auto retained_diagnostic_bytes_left = diagnostic_bytes_left;
    for (std::uint32_t p = 0; p < module.protos.size(); ++p) {
        const Proto& proto = module.protos[p];
        if (proto.operand_names.size() > limits.instructions) {
            add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                "too many operand diagnostic records");
        } else {
            for (const auto& names : proto.operand_names) {
                for (const auto* name : {&names.first, &names.second}) {
                    if (name->kind > diagnostic_detail::NameKind::constant)
                        add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                            "invalid operand diagnostic name kind");
                    if (name->text.size() > diagnostic_bytes_left)
                        add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                            "operand diagnostic name exceeds byte limit");
                    else
                        diagnostic_bytes_left -= name->text.size();
                }
            }
        }
        if (p == 0) {
            if (proto.parent != kNoParent)
                add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                    "main prototype must not have a lexical parent");
            if (proto.num_params != 0)
                add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                    "main prototype cannot declare parameters");
        } else if (proto.parent == kNoParent || proto.parent >= p) {
            add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                "prototype parent must be an earlier prototype");
        }
        if (proto.num_registers == 0)
            add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                "prototype must have at least one virtual register");
        if (proto.num_registers > limits.stack)
            add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                "register file exceeds Limits::stack");
        if (proto.num_params > proto.num_registers)
            add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                "parameter count exceeds register count");
        if (proto.upvalues.size() > 256)
            add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                "prototype has more than 255 upvalues");
        if (proto.blocks.empty())
            add(report, Severity::error, VerifyRule::structure, p, kNone, proto.span,
                "prototype has no blocks");
        if (proto.gc_roots.size() > limits.instructions)
            add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                "too many GC root ranges");

        // Upvalue descriptors refer to the lexical parent prototype.
        const Proto* parent = proto.parent != kNoParent && proto.parent < module.protos.size()
                                  ? &module.protos[proto.parent]
                                  : nullptr;
        for (std::uint32_t u = 0; u < proto.upvalues.size(); ++u) {
            const Upvalue& up = proto.upvalues[u];
            if (p == 0) {
                if (u != 0 || up.source != UpvalueSource::parent_upvalue ||
                    up.index != 0 || up.name != "_ENV")
                    add(report, Severity::error, VerifyRule::upvalue_legality, p, kNone, proto.span,
                        "main prototype upvalues must be the host-provided _ENV at index 0");
                continue;
            }
            if (parent == nullptr) continue;  // already reported parent error
            if (up.source != UpvalueSource::parent_register &&
                up.source != UpvalueSource::parent_upvalue) {
                add(report, Severity::error, VerifyRule::upvalue_legality, p, kNone, proto.span,
                    "upvalue " + std::to_string(u) + " has an unknown capture kind");
                continue;
            }
            if (up.source == UpvalueSource::parent_register) {
                if (up.index >= parent->num_registers)
                    add(report, Severity::error, VerifyRule::upvalue_bounds, p, kNone, proto.span,
                        "upvalue " + std::to_string(u) + " captures parent register " +
                            std::to_string(up.index) + " beyond the parent register file");
            } else if (up.index >= parent->upvalues.size()) {
                add(report, Severity::error, VerifyRule::upvalue_bounds, p, kNone, proto.span,
                    "upvalue " + std::to_string(u) + " captures parent upvalue " +
                        std::to_string(up.index) + " beyond the parent upvalue list");
            }
        }
        for (std::uint32_t r = 0; r < proto.gc_roots.size(); ++r) {
            const GcRoot& root = proto.gc_roots[r];
            if (static_cast<std::uint64_t>(root.first) + root.count > proto.num_registers)
                add(report, Severity::error, VerifyRule::safepoint_root, p, kNone, proto.span,
                    "GC root range " + std::to_string(r) + " is out of bounds");
        }

        std::vector<std::string> labels;
        std::size_t total_instructions = 0;
        for (std::uint32_t b = 0; b < proto.blocks.size(); ++b) {
            const Block& block = proto.blocks[b];
            if (block.id != b)
                add(report, Severity::error, VerifyRule::block_id, p, b, block.span,
                    "block id does not equal its vector position");
            if (!block.label.empty()) {
                for (const std::string& seen : labels)
                    if (seen == block.label)
                        add(report, Severity::error, VerifyRule::structure, p, b, block.span,
                            "duplicate block label '" + block.label + "'");
                labels.push_back(block.label);
            }
            if (block.instructions.empty()) {
                add(report, Severity::error, VerifyRule::terminator, p, b, block.span,
                    "block has no instructions (needs a terminator)");
                continue;
            }
            total_instructions += block.instructions.size();
            bool seen_safepoint = false;
            for (std::uint32_t i = 0; i < block.instructions.size(); ++i) {
                const Instr& instr = block.instructions[i];
                if (instr.op >= Op::count) {
                    add(report, Severity::error, VerifyRule::structure, p, b, instr.span,
                        "unknown instruction opcode");
                    continue;
                }
                if (instr.diagnostic > proto.operand_names.size()) {
                    add(report, Severity::error, VerifyRule::structure, p, b, instr.span,
                        "operand diagnostic index out of range");
                } else if (instr.diagnostic != 0) {
                    const auto& names = proto.operand_names[instr.diagnostic - 1];
                    for (const auto* name : {&names.first, &names.second}) {
                        if (name->text.size() > retained_diagnostic_bytes_left)
                            add(report, Severity::error, VerifyRule::size_limit, p, b, instr.span,
                                "retained operand diagnostic names exceed byte limit");
                        else
                            retained_diagnostic_bytes_left -= name->text.size();
                    }
                }
                const OpInfo& info = op_info(instr.op);
                const bool last = i + 1 == block.instructions.size();
                if (is_terminator(instr.op) && !last)
                    add(report, Severity::error, VerifyRule::terminator, p, b, instr.span,
                        "terminator appears before the end of the block");
                if (!is_terminator(instr.op) && last)
                    add(report, Severity::error, VerifyRule::terminator, p, b, instr.span,
                        "last instruction is not a terminator");
                if (instr.op == Op::safepoint) seen_safepoint = true;
                if ((instr.op == Op::call || instr.op == Op::tailcall || instr.op == Op::method ||
                     instr.op == Op::mm || instr.op == Op::mmun || instr.op == Op::resume) &&
                    !seen_safepoint)
                    add(report, Severity::error, VerifyRule::safepoint_root, p, b, instr.span,
                        std::string(op_name(instr.op)) +
                            " is not preceded by a safepoint in its block");

                const std::int32_t operands[3] = {instr.a, instr.b, instr.c};
                const Role roles[3] = {info.a, info.b, info.c};
                for (int k = 0; k < 3; ++k) {
                    const Role role = roles[k];
                    const std::int32_t value = operands[k];
                    if (operand_is_reg(role) && !in_range(value, proto.num_registers))
                        add(report, Severity::error, VerifyRule::register_bounds, p, b, instr.span,
                            std::string("operand '") + "abc"[k] + "' names register " +
                                std::to_string(value) + " outside [0," +
                                std::to_string(proto.num_registers) + ")");
                    else if (role == Role::k && !in_range(value, module.constants.size()))
                        add(report, Severity::error, VerifyRule::constant_bounds, p, b, instr.span,
                            std::string("operand '") + "abc"[k] + "' names constant " +
                                std::to_string(value) + " outside the constant pool");
                    else if (role == Role::block && !in_range(value, proto.blocks.size()))
                        add(report, Severity::error, VerifyRule::block_bounds, p, b, instr.span,
                            "branch target " + std::to_string(value) + " is not a block");
                    else if (role == Role::proto && !in_range(value, module.protos.size()))
                        add(report, Severity::error, VerifyRule::proto_bounds, p, b, instr.span,
                            "closure prototype " + std::to_string(value) + " is not a prototype");
                    else if (role == Role::upval && !in_range(value, proto.upvalues.size()))
                        add(report, Severity::error, VerifyRule::upvalue_bounds, p, b, instr.span,
                            "upvalue index " + std::to_string(value) + " is out of range");
                }
                // Constant typing for field/index operands. Reads carry the
                // constant in operand `c`; writes carry it in operand `b`
                // (`op_info` roles: reg_d/reg_r/k and reg_r/k/reg_r).
                const std::int32_t field_operand =
                    (instr.op == Op::getfield || instr.op == Op::getfieldraw) ? instr.c : instr.b;
                if ((instr.op == Op::getfield || instr.op == Op::getfieldraw ||
                     instr.op == Op::setfield || instr.op == Op::setfieldraw) &&
                    in_range(field_operand, module.constants.size()) &&
                    module.constants[static_cast<std::size_t>(field_operand)].kind != ConstantKind::string)
                    add(report, Severity::error, VerifyRule::constant_typing, p, b, instr.span,
                        "field name constant is not a string");
                const std::int32_t index_operand =
                    (instr.op == Op::getindex || instr.op == Op::getindexraw) ? instr.c : instr.b;
                if ((instr.op == Op::getindex || instr.op == Op::setindex || instr.op == Op::getindexraw ||
                     instr.op == Op::setindexraw) &&
                    in_range(index_operand, module.constants.size()) &&
                    module.constants[static_cast<std::size_t>(index_operand)].kind != ConstantKind::integer)
                    add(report, Severity::error, VerifyRule::constant_typing, p, b, instr.span,
                        "index constant is not an integer");
                if (instr.op == Op::loadbool && instr.b != 0 && instr.b != 1)
                    add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                        "loadbool immediate must be 0 or 1");
                if (instr.op == Op::newtable && (instr.b < 0 || instr.c < 0))
                    add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                        "newtable size hints must be non-negative");
                if (instr.op == Op::forprep || instr.op == Op::forloop) {
                    const std::int64_t end = static_cast<std::int64_t>(instr.b) + 2;
                    if (!in_range(end, proto.num_registers))
                        add(report, Severity::error, VerifyRule::register_bounds, p, b, instr.span,
                            "numeric for state exceeds the register file");
                    if ((instr.a >= instr.b && instr.a <= end) || instr.c != 0 || instr.aux != 0)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "numeric for requires a separate result and two operands");
                }
                if (instr.op == Op::safepoint) {
                    if (!in_range(instr.a, proto.gc_roots.size()))
                        add(report, Severity::error, VerifyRule::safepoint_root, p, b, instr.span,
                            "safepoint names a missing GC root range");
                    else if (instr.aux < 0 || instr.aux > 1 ||
                             (instr.aux == 1 && proto.gc_roots[instr.a].first != 0))
                        add(report, Severity::error, VerifyRule::safepoint_root, p, b, instr.span,
                            "safepoint cleanup requires a live-slot prefix");
                }
                if (instr.op == Op::vararg) {
                    if (!proto.vararg)
                        add(report, Severity::error, VerifyRule::vararg_legality, p, b, instr.span,
                            "vararg instruction in a non-variadic prototype");
                    if (instr.b < kMulti)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "vararg result count must be -1 or non-negative");
                    if (instr.b >= 0)
                        if (!in_range(instr.a, proto.num_registers) ||
                            static_cast<std::uint64_t>(instr.a) + static_cast<std::uint64_t>(instr.b) >
                                proto.num_registers)
                            add(report, Severity::error, VerifyRule::register_bounds, p, b, instr.span,
                                "vararg result range exceeds the register file");
                }
                // Call/return arity and ranges.
                if (instr.op == Op::call || instr.op == Op::tailcall) {
                    // aux == kMulti means the argument list is open (a trailing
                    // call/vararg); only the callee slot is statically known.
                    const bool open_args = instr.aux == kMulti;
                    if ((!open_args && instr.aux < 0) ||
                        !in_range(instr.b, proto.num_registers) ||
                        (!open_args &&
                         static_cast<std::uint64_t>(instr.b) + 1 +
                                 static_cast<std::uint64_t>(instr.aux) >
                             proto.num_registers))
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "call frame (function + arguments) exceeds the register file");
                }
                if (instr.op == Op::call) {
                    if (instr.c < kMulti)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "call result count must be -1 or non-negative");
                    if (instr.c > 0 &&
                        (!in_range(instr.a, proto.num_registers) ||
                         static_cast<std::uint64_t>(instr.a) + static_cast<std::uint64_t>(instr.c) >
                             proto.num_registers))
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "call result range exceeds the register file");
                    if (instr.c < 0 && !in_range(instr.a, proto.num_registers))
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "open call result base is outside the register file");
                }
                // Metatable-aware ops. `method` carries the method name in `c`
                // and an explicit (never open) argument count in `aux`; the
                // object slot `b` supplies `self`, so arguments start at `b+1`.
                if (instr.op == Op::method) {
                    if (instr.aux < 0 ||
                        !in_range(instr.b, proto.num_registers) ||
                        static_cast<std::uint64_t>(instr.b) + 1 +
                                static_cast<std::uint64_t>(instr.aux) >
                            proto.num_registers)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "method argument range exceeds the register file");
                    if (in_range(instr.c, module.constants.size()) &&
                        module.constants[static_cast<std::size_t>(instr.c)].kind !=
                            ConstantKind::string)
                        add(report, Severity::error, VerifyRule::constant_typing, p, b, instr.span,
                            "method name constant is not a string");
                }
                if (instr.op == Op::mm || instr.op == Op::mmun) {
                    if (instr.aux < 0 || instr.aux >= kMetamethodEventCount)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "metamethod event id is outside the executable vocabulary");
                }
                if (instr.op == Op::resume) {
                    if (instr.aux < 0 ||
                        static_cast<std::uint64_t>(instr.b) + 1 +
                                static_cast<std::uint64_t>(instr.aux) >
                            proto.num_registers)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "resume argument range exceeds the register file");
                    if (instr.c < kMulti ||
                        (instr.c > 0 &&
                         (!in_range(instr.a, proto.num_registers) ||
                          static_cast<std::uint64_t>(instr.a) +
                                  static_cast<std::uint64_t>(instr.c) >
                              proto.num_registers)))
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "resume result range exceeds the register file");
                }
                if (instr.op == Op::return_ || instr.op == Op::yield) {
                    if (instr.b < kMulti)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "result count must be -1 or non-negative");
                    const std::int64_t count = instr.b < 0 ? 0 : instr.b;
                    if (instr.b != 0 &&
                        (!in_range(instr.a, proto.num_registers) ||
                         static_cast<std::uint64_t>(instr.a) + static_cast<std::uint64_t>(count) >
                             proto.num_registers))
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "returned value range exceeds the register file");
                }
                if (instr.op == Op::setlist) {
                    if (instr.aux < kMulti)
                        add(report, Severity::error, VerifyRule::arity, p, b, instr.span,
                            "setlist value count must be -1 or non-negative");
                    if (!in_range(instr.a, proto.num_registers) ||
                        !in_range(instr.b, proto.num_registers))
                        add(report, Severity::error, VerifyRule::register_bounds, p, b, instr.span,
                            "setlist table or value base is outside the register file");
                    if (instr.aux >= 0 &&
                        static_cast<std::uint64_t>(instr.b) + static_cast<std::uint64_t>(instr.aux) >
                            proto.num_registers)
                        add(report, Severity::error, VerifyRule::register_bounds, p, b, instr.span,
                            "setlist value range exceeds the register file");
                }
            }
            // Multi-result adjustment rule (docs/ir.md "Open result lists"):
            // an open result list is a *same-block, adjacent* producer/consumer
            // pair. The producer is `call` with `c=-1` or `vararg` with `b=-1`;
            // the consumer is `return`/`yield` with `b=-1`, `setlist` with
            // `aux=-1`, `tailcall` with `aux=-1`, or `call` with `aux=-1`.
            // Safepoints are transparent (they read and clobber nothing). Every
            // other boundary needs an explicit count, so a list can never be
            // live across a jump, a branch or a block edge, and every register
            // range has a statically known length inside one block.
            for (std::uint32_t i = 0; i < block.instructions.size(); ++i) {
                const Instr& instr = block.instructions[i];
                const auto producer = [](const Instr& in) {
                    return (in.op == Op::call && in.c < 0) ||
                           (in.op == Op::vararg && in.b < 0);
                };
                const auto consumer = [](const Instr& in) {
                    return (in.op == Op::return_ && in.b < 0) ||
                           (in.op == Op::yield && in.b < 0) ||
                           (in.op == Op::setlist && in.aux < 0) ||
                           (in.op == Op::tailcall && in.aux < 0) ||
                           (in.op == Op::call && in.aux < 0);
                };
                const auto previous = [&](std::uint32_t from, const Instr*& out) -> bool {
                    std::size_t index = from;
                    while (index > 0) {
                        --index;
                        if (block.instructions[index].op == Op::safepoint) continue;
                        out = &block.instructions[index];
                        return true;
                    }
                    return false;
                };
                if (producer(instr)) {
                    bool consumed = false;
                    std::size_t next_index = i + 1;
                    while (next_index < block.instructions.size() &&
                           block.instructions[next_index].op == Op::safepoint)
                        ++next_index;
                    if (next_index < block.instructions.size())
                        consumed = consumer(block.instructions[next_index]);
                    if (!consumed)
                        add(report, Severity::error, VerifyRule::multret_context, p, b, instr.span,
                            "open multi-result producer is not consumed in its own block; "
                            "adjust it to an explicit count before any block boundary");
                }
                if (consumer(instr)) {
                    const Instr* prev = nullptr;
                    if (!previous(i, prev) || !producer(*prev))
                        add(report, Severity::error, VerifyRule::multret_context, p, b, instr.span,
                            "open multi-result consumer has no open producer immediately "
                            "before it in the same block");
                }
            }
        }
        if (total_instructions > limits.instructions)
            add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                "prototype instruction count exceeds Limits::instructions");

        // --- block graph, goto scope, reachability, definite assignment -----
        const std::size_t nb = proto.blocks.size();
        std::vector<std::vector<std::uint32_t>> succ(nb);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;  // from, to
        for (std::uint32_t b = 0; b < nb; ++b) {
            if (proto.blocks[b].instructions.empty()) continue;
            const Instr& term = proto.blocks[b].instructions.back();
            const std::uint32_t targets[2] = {
                term.op == Op::jmp ? static_cast<std::uint32_t>(term.a) : 0xffffffffu,
                term.op == Op::branch ? static_cast<std::uint32_t>(term.c) : 0xffffffffu};
            std::vector<std::uint32_t> tos;
            if (term.op == Op::jmp && in_range(term.a, nb)) tos.push_back(targets[0]);
            if (term.op == Op::branch) {
                if (in_range(term.b, nb)) tos.push_back(static_cast<std::uint32_t>(term.b));
                if (in_range(term.c, nb)) tos.push_back(targets[1]);
            }
            if (term.op == Op::jmp && term.aux != 0 && in_range(term.a, nb)) {
                // `c` records the number of live locals at the goto; the target
                // block records the locals live at the label. A goto may leave
                // scopes but not enter them.
                if (term.c < 0 || static_cast<std::uint64_t>(term.c) > proto.num_registers)
                    add(report, Severity::error, VerifyRule::goto_scope, p, b, term.span,
                        "goto records an invalid live-local count");
                else if (proto.blocks[targets[0]].local_base > static_cast<std::uint32_t>(term.c))
                    add(report, Severity::error, VerifyRule::goto_scope, p, b, term.span,
                        "goto jumps into the scope of a local variable");
            }
            for (std::uint32_t to : tos) {
                bool duplicate = false;
                for (std::uint32_t existing : succ[b]) duplicate = duplicate || existing == to;
                if (!duplicate) succ[b].push_back(to);
                edges.emplace_back(b, to);
            }
        }
        std::vector<bool> reachable(nb, false);
        std::vector<std::uint32_t> work;
        if (nb != 0) {
            reachable[0] = true;
            work.push_back(0);
        }
        while (!work.empty()) {
            const std::uint32_t b = work.back();
            work.pop_back();
            for (std::uint32_t to : succ[b])
                if (!reachable[to]) {
                    reachable[to] = true;
                    work.push_back(to);
                }
        }
        for (std::uint32_t b = 0; b < nb; ++b)
            if (!reachable[b])
                add(report, Severity::warning, VerifyRule::unreachable, p, b, proto.blocks[b].span,
                    "block is unreachable from the entry block");

        const std::uint32_t regs = proto.num_registers;
        std::vector<std::vector<unsigned char>> in(nb, std::vector<unsigned char>(regs, 1));
        std::vector<std::vector<unsigned char>> out(nb, std::vector<unsigned char>(regs, 0));
        if (nb != 0) {
            in[0].assign(regs, 0);
            for (std::uint32_t r = 0; r < proto.num_params && r < regs; ++r) in[0][r] = 1;
        }
        const auto each_read = [&](const Instr& ins, auto&& fn) {
            if (ins.op == Op::forprep || ins.op == Op::forloop) {
                for (std::int64_t r = ins.b; r < static_cast<std::int64_t>(ins.b) + 3; ++r)
                    if (in_range(r, regs)) fn(static_cast<std::uint32_t>(r));
                return;
            }
            if (ins.op == Op::call || ins.op == Op::tailcall) {
                if (in_range(ins.b, regs)) fn(static_cast<std::uint32_t>(ins.b));
                for (std::int32_t k = 1; k <= ins.aux; ++k)
                    if (in_range(ins.b + k, regs)) fn(static_cast<std::uint32_t>(ins.b + k));
                return;
            }
            if (ins.op == Op::return_ || ins.op == Op::yield) {
                if (ins.b == 0) return;
                const std::int64_t end = ins.b < 0 ? regs : static_cast<std::int64_t>(ins.a) + ins.b;
                for (std::int64_t r = ins.a; r < end; ++r)
                    if (in_range(r, regs)) fn(static_cast<std::uint32_t>(r));
                return;
            }
            if (ins.op == Op::setlist) {
                if (in_range(ins.a, regs)) fn(static_cast<std::uint32_t>(ins.a));
                const std::int64_t end = ins.aux < 0 ? regs
                                                    : static_cast<std::int64_t>(ins.b) + ins.aux;
                for (std::int64_t r = ins.b; r < end; ++r)
                    if (in_range(r, regs)) fn(static_cast<std::uint32_t>(r));
                return;
            }
            // `method`/`resume` read the object/thread slot plus a contiguous
            // argument range above it, like `call` reads callee + arguments.
            if (ins.op == Op::method || ins.op == Op::resume) {
                if (in_range(ins.b, regs)) fn(static_cast<std::uint32_t>(ins.b));
                for (std::int32_t k = 1; k <= ins.aux; ++k)
                    if (in_range(ins.b + k, regs)) fn(static_cast<std::uint32_t>(ins.b + k));
                return;
            }
            if (ins.op == Op::vararg) return;
            const OpInfo& info = op_info(ins.op);
            const std::int32_t operands[3] = {ins.a, ins.b, ins.c};
            const Role roles[3] = {info.a, info.b, info.c};
            for (int k = 0; k < 3; ++k)
                if ((roles[k] == Role::reg_r || roles[k] == Role::reg_r2 ||
                     roles[k] == Role::reg_r3) &&
                    in_range(operands[k], regs))
                    fn(static_cast<std::uint32_t>(operands[k]));
        };
        const auto each_write = [&](const Instr& ins, auto&& fn) {
            auto range = [&](std::int64_t first, std::int64_t count) {
                for (std::int64_t r = first; r < first + count; ++r)
                    if (in_range(r, regs)) fn(static_cast<std::uint32_t>(r));
            };
            if (ins.op == Op::call) {
                if (ins.c == 0) return;
                if (ins.c < 0) range(ins.a, static_cast<std::int64_t>(regs) - ins.a);
                else range(ins.a, ins.c);
                return;
            }
            if (ins.op == Op::vararg) {
                if (ins.b < 0) range(ins.a, static_cast<std::int64_t>(regs) - ins.a);
                else range(ins.a, ins.b);
                return;
            }
            if (ins.op == Op::resume) {
                if (ins.c == 0) return;
                if (ins.c < 0) range(ins.a, static_cast<std::int64_t>(regs) - ins.a);
                else range(ins.a, ins.c);
                return;
            }
            std::uint32_t reg = 0;
            if (written_register(ins, reg) && reg < regs) fn(reg);
        };
        const std::uint64_t iteration_cap =
            static_cast<std::uint64_t>(nb) * (regs + 2) + 1024;
        std::uint64_t iterations = 0;
        bool changed = true;
        while (changed) {
            changed = false;
            if (++iterations > iteration_cap) {
                add(report, Severity::error, VerifyRule::size_limit, p, kNone, proto.span,
                    "definite-assignment fixpoint did not converge");
                break;
            }
            for (std::uint32_t b = 0; b < nb; ++b) {
                if (!reachable[b]) continue;
                std::vector<unsigned char> state = in[b];
                for (const Instr& ins : proto.blocks[b].instructions)
                    each_write(ins, [&](std::uint32_t r) { state[r] = 1; });
                if (state != out[b]) {
                    out[b] = state;
                    changed = true;
                }
                for (std::uint32_t to : succ[b])
                    for (std::uint32_t r = 0; r < regs; ++r)
                        if (in[to][r] && !state[r]) {
                            in[to][r] = 0;
                            changed = true;
                        }
            }
        }
        for (std::uint32_t b = 0; b < nb; ++b) {
            if (!reachable[b]) continue;
            std::vector<unsigned char> state = in[b];
            for (const Instr& ins : proto.blocks[b].instructions) {
                each_read(ins, [&](std::uint32_t r) {
                    if (!state[r])
                        add(report, Severity::error, VerifyRule::definite_assignment, p, b, ins.span,
                            "register " + std::to_string(r) +
                                " is read before it is definitely assigned");
                    state[r] = 1;
                });
                each_write(ins, [&](std::uint32_t r) { state[r] = 1; });
            }
        }
    }
    return report;
}

inline void verify_or_throw(const Module& module, const Limits& limits) {
    const VerifyReport report = verify(module, limits);
    if (!report.ok()) {
        for (const VerifyDiagnostic& diagnostic : report.diagnostics) {
            if (diagnostic.severity != Severity::error) continue;
            throw Error(diagnostic.span,
                        std::string("IR verification failed [") + verify_rule_name(diagnostic.rule) +
                            "]: " + diagnostic.message,
                        ErrorCategory::internal);
        }
    }
}

// ---------------------------------------------------------------------------
// Verifier-gated optimisation
// ---------------------------------------------------------------------------

}  // namespace ir
}  // namespace ccamr

// `optimize` is a bounded, deterministic, verifier-gated pass over a valid
// module. It performs two local transformations (docs/ir.md "Optimisation"):
//
//  * constant folding of pure number/bit-vector ops whose operands are known
//    constants in the same block, only when the operation can never raise a
//    Lua error, so error behaviour is preserved;
//  * dead-store elimination of pure instructions whose written registers are
//    not live on any path (a conservative whole-procedure liveness fixpoint).
//
// Instructions that may call a metamethod or a native function, may raise,
// touch a table, synchronise GC, or control flow are never removed or
// reordered. The pass works on a copy and commits it only after the result
// re-verifies under the same `Limits`, so every format-1 invariant is kept.
namespace ccamr {
namespace ir {
namespace optimize_detail {

inline std::int64_t wrap_from(std::uint64_t bits) noexcept {
    std::int64_t value = 0;
    static_assert(sizeof value == sizeof bits, "Lua integers are 64-bit here");
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

inline std::uint64_t bits_of(std::int64_t value) noexcept {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

inline std::uint64_t bits_of_float(double value) noexcept {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

inline std::int64_t wrap_add(std::int64_t a, std::int64_t b) noexcept {
    return wrap_from(bits_of(a) + bits_of(b));
}
inline std::int64_t wrap_sub(std::int64_t a, std::int64_t b) noexcept {
    return wrap_from(bits_of(a) - bits_of(b));
}
inline std::int64_t wrap_mul(std::int64_t a, std::int64_t b) noexcept {
    return wrap_from(bits_of(a) * bits_of(b));
}
inline std::int64_t wrap_neg(std::int64_t a) noexcept {
    return wrap_from(std::uint64_t(0) - bits_of(a));
}

/// Lua 5.4 `luaV_shiftl`: negative counts shift right, |count| >= 64 is zero,
/// and shifts operate on the unsigned bit pattern.
inline std::int64_t shift_left(std::int64_t value, std::int64_t count) noexcept {
    if (count < 0) return count <= -64 ? 0 : wrap_from(bits_of(value) >> (-count));
    return count >= 64 ? 0 : wrap_from(bits_of(value) << count);
}

/// Bit-exact constant identity: `==` would merge -0.0 with 0.0 and would
/// never match a NaN payload, both of which change observable results.
inline bool same_constant(const Constant& a, const Constant& b) noexcept {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case ConstantKind::nil: return true;
    case ConstantKind::boolean: return a.boolean == b.boolean;
    case ConstantKind::integer: return a.integer == b.integer;
    case ConstantKind::floating: return bits_of_float(a.floating) == bits_of_float(b.floating);
    case ConstantKind::string: return a.string == b.string;
    }
    return false;
}

inline bool is_number(const Constant& c) noexcept {
    return c.kind == ConstantKind::integer || c.kind == ConstantKind::floating;
}
inline bool is_integer(const Constant& c) noexcept { return c.kind == ConstantKind::integer; }
inline double as_double(const Constant& c) noexcept {
    return c.kind == ConstantKind::integer ? static_cast<double>(c.integer) : c.floating;
}

inline bool fold_unary(const Constant& a, Op op, Constant& out) noexcept {
    out = Constant{};
    switch (op) {
    case Op::unm:
        if (a.kind == ConstantKind::integer) {
            out.kind = ConstantKind::integer;
            out.integer = wrap_neg(a.integer);
            return true;
        }
        if (a.kind == ConstantKind::floating) {
            out.kind = ConstantKind::floating;
            out.floating = -a.floating;
            return true;
        }
        return false;
    case Op::bnot:
        if (a.kind != ConstantKind::integer) return false;
        out.kind = ConstantKind::integer;
        out.integer = wrap_from(~bits_of(a.integer));
        return true;
    default: return false;
    }
}

/// Fold a binary pure number/bit-vector op. Only operations that cannot raise
/// are folded: `idiv`/`mod` raise on a zero divisor, and comparisons involve
/// coercions and NaN ordering, so both stay in the instruction stream.
inline bool fold_binary(const Constant& a, const Constant& b, Op op, Constant& out) noexcept {
    out = Constant{};
    if (!is_number(a) || !is_number(b)) return false;
    const bool ints = is_integer(a) && is_integer(b);
    switch (op) {
    case Op::add: case Op::sub: case Op::mul:
        if (ints) {
            out.kind = ConstantKind::integer;
            out.integer = op == Op::add   ? wrap_add(a.integer, b.integer)
                          : op == Op::sub ? wrap_sub(a.integer, b.integer)
                                          : wrap_mul(a.integer, b.integer);
        } else {
            out.kind = ConstantKind::floating;
            out.floating = op == Op::add   ? as_double(a) + as_double(b)
                           : op == Op::sub ? as_double(a) - as_double(b)
                                           : as_double(a) * as_double(b);
        }
        return true;
    case Op::div:
        out.kind = ConstantKind::floating;
        out.floating = as_double(a) / as_double(b);
        return true;
    case Op::pow:
        out.kind = ConstantKind::floating;
        out.floating = std::pow(as_double(a), as_double(b));
        return true;
    case Op::band: case Op::bor: case Op::bxor:
        if (!ints) return false;
        out.kind = ConstantKind::integer;
        out.integer = wrap_from(op == Op::band ? (bits_of(a.integer) & bits_of(b.integer))
                               : op == Op::bor  ? (bits_of(a.integer) | bits_of(b.integer))
                                                : (bits_of(a.integer) ^ bits_of(b.integer)));
        return true;
    case Op::shl:
        if (!ints) return false;
        out.kind = ConstantKind::integer;
        out.integer = shift_left(a.integer, b.integer);
        return true;
    case Op::shr:
        if (!ints) return false;
        out.kind = ConstantKind::integer;
        out.integer = shift_left(a.integer, wrap_neg(b.integer));
        return true;
    default: return false;
    }
}

/// True when deleting `in` observes nothing: it writes registers only and never
/// calls, stores, raises, synchronises GC or branches. Arithmetic, comparison,
/// table and string ops stay because they can dispatch a metamethod or raise;
/// `safepoint`, `close`, `tbc`, `setupval`, `error`, `yield` and every
/// call-like op have effects.
inline bool deletable(const Instr& in) noexcept {
    switch (in.op) {
    case Op::nop: case Op::loadk: case Op::loadnil: case Op::loadbool: case Op::move:
    case Op::closure: case Op::getupval: case Op::newtable: case Op::getmetatable:
        return true;
    case Op::vararg: return in.b >= 0;
    default: return false;
    }
}

template <typename Fn>
inline void for_each_write(const Instr& in, std::uint32_t regs, Fn&& fn) {
    const auto range = [&](std::int32_t first, std::int32_t count) {
        if (count < 0 || first < 0) return;
        const std::int64_t end = static_cast<std::int64_t>(first) + count;
        for (std::int64_t r = first; r < end && r < static_cast<std::int64_t>(regs); ++r)
            fn(static_cast<std::uint32_t>(r));
    };
    if (in.op == Op::call) {
        if (in.c == 0) return;
        range(in.a, in.c < 0 ? static_cast<std::int32_t>(regs) - in.a : in.c);
        return;
    }
    if (in.op == Op::vararg) {
        range(in.a, in.b < 0 ? static_cast<std::int32_t>(regs) - in.a : in.b);
        return;
    }
    if (in.op == Op::forprep) range(in.b, 3);
    if (in.op == Op::forloop) range(in.b, 2);
    std::uint32_t reg = 0;
    if (written_register(in, reg) && reg < regs) fn(reg);
}

template <typename Fn>
inline void for_each_read(const Instr& in, std::uint32_t regs, Fn&& fn) {
    const auto range = [&](std::int32_t first, std::int32_t count) {
        if (count < 0 || first < 0) return;
        const std::int64_t end = static_cast<std::int64_t>(first) + count;
        for (std::int64_t r = first; r < end && r < static_cast<std::int64_t>(regs); ++r)
            fn(static_cast<std::uint32_t>(r));
    };
    switch (in.op) {
    case Op::forprep: case Op::forloop:
        range(in.b, 3);
        return;
    case Op::call: case Op::tailcall:
        if (in.b >= 0 && in.b < static_cast<std::int32_t>(regs))
            fn(static_cast<std::uint32_t>(in.b));
        range(in.b >= 0 ? in.b + 1 : -1, in.aux);
        return;
    case Op::method: case Op::resume:
        if (in.b >= 0 && in.b < static_cast<std::int32_t>(regs))
            fn(static_cast<std::uint32_t>(in.b));
        range(in.b >= 0 ? in.b + 1 : -1, in.aux);
        return;
    case Op::return_: case Op::yield:
        if (in.b == 0) return;
        range(in.a, in.b < 0 ? static_cast<std::int32_t>(regs) - in.a : in.b);
        return;
    case Op::setlist:
        if (in.a >= 0 && in.a < static_cast<std::int32_t>(regs))
            fn(static_cast<std::uint32_t>(in.a));
        range(in.b, in.aux < 0 ? static_cast<std::int32_t>(regs) - in.b : in.aux);
        return;
    case Op::vararg: return;
    default: break;
    }
    const OpInfo& info = op_info(in.op);
    const std::int32_t operands[3] = {in.a, in.b, in.c};
    const Role roles[3] = {info.a, info.b, info.c};
    for (int k = 0; k < 3; ++k)
        if ((roles[k] == Role::reg_r || roles[k] == Role::reg_r2 || roles[k] == Role::reg_r3) &&
            operands[k] >= 0 && operands[k] < static_cast<std::int32_t>(regs))
            fn(static_cast<std::uint32_t>(operands[k]));
}

inline bool intern_constant(Module& module, const Constant& constant, const Limits& limits,
                            std::uint32_t& index) {
    for (std::size_t i = 0; i < module.constants.size(); ++i)
        if (same_constant(module.constants[i], constant)) {
            index = static_cast<std::uint32_t>(i);
            return true;
        }
    if (module.constants.size() >= limits.tokens) return false;
    module.constants.push_back(constant);
    index = static_cast<std::uint32_t>(module.constants.size() - 1);
    return true;
}

inline std::size_t fold_block(Module& module, const Proto& proto, Block& block,
                              const Limits& limits) {
    std::size_t folded = 0;
    std::vector<std::int32_t> known(proto.num_registers, -1);
    for (Instr& in : block.instructions) {
        const bool unary = in.op == Op::unm || in.op == Op::bnot;
        const bool binary = !unary && (in.op == Op::add || in.op == Op::sub ||
                                       in.op == Op::mul || in.op == Op::div ||
                                       in.op == Op::pow || in.op == Op::band ||
                                       in.op == Op::bor || in.op == Op::bxor ||
                                       in.op == Op::shl || in.op == Op::shr);
        if ((unary || binary) && in.a >= 0 && in.b >= 0 &&
            static_cast<std::size_t>(in.b) < known.size() && known[in.b] >= 0 &&
            static_cast<std::size_t>(known[in.b]) < module.constants.size()) {
            const Constant& lhs = module.constants[static_cast<std::size_t>(known[in.b])];
            Constant result;
            bool folded_ok = false;
            if (unary) {
                folded_ok = fold_unary(lhs, in.op, result);
            } else if (in.c >= 0 && static_cast<std::size_t>(in.c) < known.size() &&
                       known[in.c] >= 0 &&
                       static_cast<std::size_t>(known[in.c]) < module.constants.size()) {
                folded_ok = fold_binary(lhs, module.constants[static_cast<std::size_t>(known[in.c])],
                                        in.op, result);
            }
            std::uint32_t index = 0;
            if (folded_ok && intern_constant(module, result, limits, index)) {
                in.op = Op::loadk;
                in.b = static_cast<std::int32_t>(index);
                in.c = 0;
                in.aux = 0;
                ++folded;
            }
        }
        for_each_write(in, proto.num_registers, [&](std::uint32_t r) { known[r] = -1; });
        if (in.op == Op::loadk && in.a >= 0 && in.b >= 0 &&
            static_cast<std::size_t>(in.a) < known.size() &&
            static_cast<std::size_t>(in.b) < module.constants.size())
            known[static_cast<std::size_t>(in.a)] = in.b;
    }
    return folded;
}

inline std::size_t dce_proto(Proto& proto) {
    const std::size_t nb = proto.blocks.size();
    const std::uint32_t regs = proto.num_registers;
    if (nb == 0 || regs == 0) return 0;
    using Bits = std::vector<unsigned char>;
    std::vector<std::vector<std::uint32_t>> succ(nb);
    for (std::size_t b = 0; b < nb; ++b) {
        const Block& block = proto.blocks[b];
        if (block.instructions.empty()) continue;
        const Instr& term = block.instructions.back();
        const auto add_target = [&](std::int32_t target) {
            if (target >= 0 && static_cast<std::size_t>(target) < nb)
                succ[b].push_back(static_cast<std::uint32_t>(target));
        };
        if (term.op == Op::jmp) {
            add_target(term.a);
        } else if (term.op == Op::branch) {
            add_target(term.b);
            add_target(term.c);
        } else if (!is_terminator(term.op) && b + 1 < nb) {
            succ[b].push_back(static_cast<std::uint32_t>(b + 1));
        }
    }
    std::vector<Bits> use(nb, Bits(regs, 0)), def = use, live_in = use, live_out = use;
    for (std::size_t b = 0; b < nb; ++b)
        for (const Instr& in : proto.blocks[b].instructions) {
            for_each_read(in, regs, [&](std::uint32_t r) {
                if (!def[b][r]) use[b][r] = 1;
            });
            for_each_write(in, regs, [&](std::uint32_t r) { def[b][r] = 1; });
        }
    const std::uint64_t cap = static_cast<std::uint64_t>(nb) * (regs + 2) + 1024;
    std::uint64_t iterations = 0;
    bool changed = true;
    while (changed && iterations <= cap) {
        changed = false;
        ++iterations;
        for (std::size_t b = nb; b-- > 0;) {
            Bits out(regs, 0);
            for (std::uint32_t to : succ[b])
                for (std::uint32_t r = 0; r < regs; ++r)
                    if (live_in[to][r]) out[r] = 1;
            Bits in(regs, 0);
            for (std::uint32_t r = 0; r < regs; ++r) in[r] = use[b][r] || (out[r] && !def[b][r]);
            if (out != live_out[b] || in != live_in[b]) {
                live_out[b] = std::move(out);
                live_in[b] = std::move(in);
                changed = true;
            }
        }
    }
    std::size_t removed = 0;
    std::vector<std::uint32_t> targets;
    for (std::size_t b = 0; b < nb; ++b) {
        Block& block = proto.blocks[b];
        std::vector<unsigned char> alive = live_out[b];
        std::vector<unsigned char> keep(block.instructions.size(), 1);
        for (std::size_t i = block.instructions.size(); i-- > 0;) {
            const Instr& in = block.instructions[i];
            bool dead = in.op == Op::nop;
            if (!dead && deletable(in)) {
                targets.clear();
                for_each_write(in, regs, [&](std::uint32_t r) { targets.push_back(r); });
                dead = !targets.empty();
                for (std::uint32_t r : targets)
                    if (alive[r]) dead = false;
            }
            if (dead) {
                keep[i] = 0;
                ++removed;
                continue;
            }
            for_each_write(in, regs, [&](std::uint32_t r) { alive[r] = 0; });
            for_each_read(in, regs, [&](std::uint32_t r) { alive[r] = 1; });
        }
        if (removed == 0 && keep.size() == block.instructions.size()) continue;
        std::size_t out = 0;
        for (std::size_t i = 0; i < block.instructions.size(); ++i)
            if (keep[i]) block.instructions[out++] = std::move(block.instructions[i]);
        block.instructions.resize(out);
        if (block.instructions.empty())
            block.instructions.push_back(Instr{Op::nop, 0, 0, 0, 0, block.span});
    }
    return removed;
}

}  // namespace optimize_detail

/// Result of a successful optimisation run. Counts are deterministic for a
/// given input module and `Limits`.
struct OptimizeStats {
    std::size_t folded = 0;   // instructions replaced by a constant load
    std::size_t removed = 0;  // dead instructions deleted
    bool changed() const noexcept { return folded != 0 || removed != 0; }
};

/// Optimise `module` in place. The input must verify, the pass works on a copy,
/// and the result is re-verified with the same `Limits` before it is committed:
/// a module that leaves `optimize` is always a valid format-1 module. Throws
/// `ccamr::Error` (`internal`) when either check fails, leaving `module`
/// unchanged.
inline OptimizeStats optimize(Module& module, const Limits& limits = {}) {
    verify_or_throw(module, limits);
    Module work = module;
    OptimizeStats stats;
    for (Proto& proto : work.protos) {
        for (Block& block : proto.blocks)
            stats.folded += optimize_detail::fold_block(work, proto, block, limits);
        stats.removed += optimize_detail::dce_proto(proto);
    }
    verify_or_throw(work, limits);
    module = std::move(work);
    return stats;
}

}  // namespace ir
}  // namespace ccamr
