#pragma once
#include "object.hpp"
#include <optional>
#include <utility>

namespace p8code {
namespace optimizer_detail {

// LDC is also used for resource-bearing values, such as UTF-8 literals.
inline std::optional<Constant> scalar_literal(const Module& m, const Instruction& i) {
    if (i.op != Opcode::LDI && i.op != Opcode::LDC) return {};
    const auto type = arg(i, 0);
    if (!scalar(m.types[type])) return {};
    if (i.op == Opcode::LDC) return m.constants[arg(i, 1)];
    return Constant{type, static_cast<Word>(i.args[1]) & mask(m.types[type].arg)};
}

inline std::optional<Instruction> materialize(const Module& m, Constant c) {
    const auto& type = m.types[c.type];
    if (type.kind == Kind::sint)
        return Instruction{Opcode::LDI, {c.type, ds::sext_i64(c.bits, type.arg)}};
    if (c.bits <= static_cast<Word>(std::numeric_limits<std::int64_t>::max()))
        return Instruction{Opcode::LDI, {c.type, static_cast<std::int64_t>(c.bits)}};
    // LDI cannot encode the upper half of u64. Reuse an existing entry;
    // never grow the pool or change an existing constant ID.
    const auto found = std::find(m.constants.begin(), m.constants.end(), c);
    if (found != m.constants.end())
        return Instruction{Opcode::LDC, {c.type, found - m.constants.begin()}};
    return {};
}

inline unsigned numeric_arity(Opcode op) {
    using O = Opcode;
    switch (op) {
    case O::NEG: case O::BNOT: case O::CONV:
        return 1;
    case O::ADD: case O::SUB: case O::MUL: case O::DIV: case O::REM:
    case O::BAND: case O::BOR: case O::BXOR: case O::SHL: case O::SHR: case O::CMP:
        return 2;
    default:
        return 0;
    }
}

// These identities hold across every allowed overflow/shift mode. Keep
// the left operand's producer in place, even if it has effects or can trap.
inline bool right_identity(Opcode op, const Type& type, Word bits) {
    using O = Opcode;
    switch (op) {
    case O::ADD: case O::SUB: case O::BOR: case O::BXOR: case O::SHL: case O::SHR:
        return bits == 0;
    case O::MUL: case O::DIV:
        return bits == 1;
    case O::BAND:
        return bits == mask(type.arg);
    default:
        return false;
    }
}

inline bool rewrite_numeric(const Module& m, std::vector<Instruction>& code,
                            const Instruction& i) {
    const auto arity = numeric_arity(i.op);
    if (!arity || code.empty()) return false;
    const auto right = scalar_literal(m, code.back());
    if (!right) return false;
    const auto& type = m.types[arg(i, 0)];
    if (arity == 2 && right_identity(i.op, type, right->bits)) {
        code.pop_back();
        return true;
    }
    if (code.size() < arity) return false;
    const auto first = code.size() - arity;
    const auto left = arity == 1 ? right : scalar_literal(m, code[first]);
    if (!left) return false;

    Constant result{i.op == Opcode::CMP ? boolean : left->type, 0};
    try {
        if (i.op == Opcode::CONV) {
            result.type = arg(i, 1);
            result.bits = convert(type, m.types[result.type], left->bits, arg(i, 2));
        } else {
            const auto selector = i.args.size() == 2 ? arg(i, 1) : 0;
            result.bits = evaluate(i.op, type, left->bits, arity == 2 ? right->bits : 0, selector);
        }
    } catch (const Error&) {
        // A structural trap still belongs at its original execution point.
        return false;
    }
    auto replacement = materialize(m, result);
    if (!replacement) return false;

    // Keep the object encodable even if it was already at the byte limit.
    Bytes bytes;
    encode_instruction(bytes, *replacement);
    const auto replacement_size = bytes.size();
    bytes.clear();
    encode_instruction(bytes, i);
    for (auto k = first; k < code.size(); ++k) encode_instruction(bytes, code[k]);
    if (replacement_size > bytes.size()) return false;

    code.resize(first);
    code.push_back(std::move(*replacement));
    return true;
}

inline void optimize_block(const Module& m, std::vector<Instruction>& code) {
    std::vector<Instruction> out;
    out.reserve(code.size());
    for (auto& i : code) {
        if (i.op == Opcode::NOP) continue;
        if ((i.op == Opcode::POP || i.op == Opcode::DROP) && !out.empty()
            && scalar_literal(m, out.back())) {
            out.pop_back();
            continue;
        }
        if (!rewrite_numeric(m, out, i)) out.push_back(std::move(i));
    }
    code = std::move(out);
}
} // namespace optimizer_detail

// Verify both sides of the transformation. Every rewrite is block-local:
// block inputs, terminators, and all non-code descriptors retain their IDs.
inline Module optimize(Module m) {
    verify(m);
    for (auto& f : m.functions)
        for (auto& b : f.blocks) optimizer_detail::optimize_block(m, b.code);
    verify(m);
    return m;
}
} // namespace p8code
