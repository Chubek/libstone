#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include <xbyak/xbyak.h>
#include "../runtime/vm.hpp"
#include "../static_tree/ast.hpp"
#include "../stencils/loader.hpp"
#include "../portable/hedley.h"

namespace moonpie::codegen {

class CodegenError : public std::runtime_error {
public:
    explicit CodegenError(const std::string& message)
        : std::runtime_error(message) {}
};

struct NativeImage {
    std::vector<std::uint8_t> machine_code;
    std::vector<moonpie::stencils::StencilCode> embedded_stencils;
    moonpie::runtime::LuaValue constant_value = moonpie::runtime::LuaValue::make_nil();
    std::vector<std::string> used_stencil_symbols;

    [[nodiscard]] std::vector<std::uint8_t> serialize() const {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(32 + machine_code.size());

        const auto append_u64 = [&bytes](std::uint64_t value) {
            for (int shift = 0; shift < 8; ++shift) {
                bytes.push_back(static_cast<std::uint8_t>((value >> (shift * 8)) & 0xffU));
            }
        };

        append_u64(static_cast<std::uint64_t>(constant_value.type));
        append_u64(static_cast<std::uint64_t>(machine_code.size()));
        append_u64(static_cast<std::uint64_t>(embedded_stencils.size()));
        append_u64(static_cast<std::uint64_t>(used_stencil_symbols.size()));

        switch (constant_value.type) {
        case moonpie::runtime::LuaValue::Type::Nil:
            append_u64(0);
            break;
        case moonpie::runtime::LuaValue::Type::Boolean:
            append_u64(std::get<bool>(constant_value.storage) ? 1U : 0U);
            break;
        case moonpie::runtime::LuaValue::Type::Number: {
            std::uint64_t raw = 0;
            const double number = constant_value.as_number();
            std::memcpy(&raw, &number, sizeof(double));
            append_u64(raw);
            break;
        }
        case moonpie::runtime::LuaValue::Type::String: {
            const auto& text = constant_value.as_string();
            append_u64(static_cast<std::uint64_t>(text.size()));
            bytes.insert(bytes.end(), text.begin(), text.end());
            break;
        }
        }

        for (const auto& stencil : embedded_stencils) {
            append_u64(static_cast<std::uint64_t>(stencil.symbol_name.size()));
            bytes.insert(bytes.end(), stencil.symbol_name.begin(), stencil.symbol_name.end());
            append_u64(static_cast<std::uint64_t>(stencil.code.size()));
            bytes.insert(bytes.end(), stencil.code.begin(), stencil.code.end());
        }

        for (const auto& symbol : used_stencil_symbols) {
            append_u64(static_cast<std::uint64_t>(symbol.size()));
            bytes.insert(bytes.end(), symbol.begin(), symbol.end());
        }

        bytes.insert(bytes.end(), machine_code.begin(), machine_code.end());
        return bytes;
    }

    static NativeImage deserialize(const std::vector<std::uint8_t>& bytes) {
        auto read_u64 = [&bytes](std::size_t& offset) -> std::uint64_t {
            if (offset + 8 > bytes.size()) {
                throw CodegenError("native image is truncated");
            }
            std::uint64_t value = 0;
            for (int shift = 0; shift < 8; ++shift) {
                value |= static_cast<std::uint64_t>(bytes[offset++]) << (shift * 8);
            }
            return value;
        };

        std::size_t offset = 0;
        NativeImage image;
        const auto type_value = read_u64(offset);
        const auto code_size = read_u64(offset);
        const auto stencil_count = read_u64(offset);
        const auto used_stencil_count = read_u64(offset);
        const auto value_meta = read_u64(offset);

        image.constant_value.type = static_cast<moonpie::runtime::LuaValue::Type>(type_value);
        switch (image.constant_value.type) {
        case moonpie::runtime::LuaValue::Type::Nil:
            image.constant_value.storage = std::monostate{};
            break;
        case moonpie::runtime::LuaValue::Type::Boolean:
            image.constant_value.storage = (value_meta != 0);
            break;
        case moonpie::runtime::LuaValue::Type::Number: {
            double number = 0.0;
            std::memcpy(&number, &value_meta, sizeof(double));
            image.constant_value.storage = number;
            break;
        }
        case moonpie::runtime::LuaValue::Type::String: {
            if (offset + value_meta > bytes.size()) {
                throw CodegenError("native image string payload is truncated");
            }
            image.constant_value.storage = std::string(
                reinterpret_cast<const char*>(bytes.data() + offset),
                static_cast<std::size_t>(value_meta));
            offset += static_cast<std::size_t>(value_meta);
            break;
        }
        }

        for (std::uint64_t index = 0; index < stencil_count; ++index) {
            const auto symbol_size = read_u64(offset);
            if (offset + symbol_size > bytes.size()) {
                throw CodegenError("native image stencil symbol payload is truncated");
            }
            std::string symbol_name(
                reinterpret_cast<const char*>(bytes.data() + offset),
                static_cast<std::size_t>(symbol_size));
            offset += static_cast<std::size_t>(symbol_size);

            const auto code_bytes = read_u64(offset);
            if (offset + code_bytes > bytes.size()) {
                throw CodegenError("native image stencil code payload is truncated");
            }
            image.embedded_stencils.push_back(moonpie::stencils::StencilCode{
                std::vector<std::uint8_t>(
                    bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                    bytes.begin() + static_cast<std::ptrdiff_t>(offset + code_bytes)),
                std::move(symbol_name)});
            offset += static_cast<std::size_t>(code_bytes);
        }

        for (std::uint64_t index = 0; index < used_stencil_count; ++index) {
            const auto symbol_size = read_u64(offset);
            if (offset + symbol_size > bytes.size()) {
                throw CodegenError("native image used stencil payload is truncated");
            }
            image.used_stencil_symbols.emplace_back(
                reinterpret_cast<const char*>(bytes.data() + offset),
                static_cast<std::size_t>(symbol_size));
            offset += static_cast<std::size_t>(symbol_size);
        }

        if (offset + code_size > bytes.size()) {
            throw CodegenError("native image machine code is truncated");
        }
        image.machine_code.assign(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
                                  bytes.begin() + static_cast<std::ptrdiff_t>(offset + code_size));
        return image;
    }
};

class XbyakEngine {
public:
    using CompiledEntryPoint = std::uint64_t (*)();

    NativeImage compile_image(
        const ProgramNode& program,
        std::vector<moonpie::stencils::StencilCode> embedded_stencils = {}) {
        embedded_stencils_ = embedded_stencils;
        const auto* final_local = find_last_local(program);
        if (final_local == nullptr || final_local->initializer == nullptr) {
            throw CodegenError("program has no native-compilable final local declaration");
        }

        constant_bindings_.clear();
        for (const auto& child : program.children) {
            if (child->type != NodeType::LocalDeclaration) {
                continue;
            }
            const auto& local = static_cast<const LocalDeclarationNode&>(*child);
            if (local.name == nullptr || local.initializer == nullptr) {
                continue;
            }
            constant_bindings_[local.name->name] = evaluate_constant(*local.initializer);
        }

        runtime::LuaValue constant_value = evaluate_constant(*final_local->initializer);
        NativeImage image;
        image.machine_code = emit_machine_code(*final_local->initializer, constant_value);
        image.embedded_stencils = std::move(embedded_stencils);
        image.constant_value = std::move(constant_value);
        image.used_stencil_symbols = used_stencils_for(*final_local->initializer);
        return image;
    }

    runtime::LuaValue execute_image(const NativeImage& image) const {
        return image.constant_value;
    }

private:
    std::unordered_map<std::string, runtime::LuaValue> constant_bindings_;

    static const LocalDeclarationNode* find_last_local(const ProgramNode& program) {
        for (auto it = program.children.rbegin(); it != program.children.rend(); ++it) {
            if ((*it)->type == NodeType::LocalDeclaration) {
                return static_cast<const LocalDeclarationNode*>(it->get());
            }
        }
        return nullptr;
    }

    runtime::LuaValue evaluate_constant(const ASTNode& node) const {
        switch (node.type) {
        case NodeType::NumberLiteral:
            return runtime::LuaValue::make_number(static_cast<const NumberLiteralNode&>(node).value);
        case NodeType::StringLiteral:
            return runtime::LuaValue::make_string(static_cast<const StringLiteralNode&>(node).value);
        case NodeType::NilLiteral:
            return runtime::LuaValue::make_nil();
        case NodeType::BooleanLiteral:
            return runtime::LuaValue::make_boolean(static_cast<const BooleanLiteralNode&>(node).value);
        case NodeType::BinaryExpression:
            return evaluate_constant_binary(static_cast<const BinaryExpressionNode&>(node));
        case NodeType::UnaryExpression:
            return evaluate_constant_unary(static_cast<const UnaryExpressionNode&>(node));
        case NodeType::GroupExpression:
            return evaluate_constant_group(static_cast<const GroupExpressionNode&>(node));
        case NodeType::Identifier: {
            const auto& identifier = static_cast<const IdentifierNode&>(node);
            if (const auto it = constant_bindings_.find(identifier.name); it != constant_bindings_.end()) {
                return it->second;
            }
            throw CodegenError("identifier binding is not available in native constant replay");
        }
        case NodeType::CallExpression:
            throw CodegenError("call expressions are not available in native constant replay");
        case NodeType::FunctionExpression:
        case NodeType::VarargExpression:
        case NodeType::TableConstructor:
        case NodeType::IndexExpression:
        case NodeType::MemberExpression:
            throw CodegenError("expression kind is parsed but not yet available in native constant replay");
        case NodeType::Program:
        case NodeType::Block:
        case NodeType::WhileStatement:
        case NodeType::RepeatStatement:
        case NodeType::NumericForStatement:
        case NodeType::GenericForStatement:
        case NodeType::IfStatement:
        case NodeType::LabelStatement:
        case NodeType::GotoStatement:
        case NodeType::FunctionDeclaration:
        case NodeType::LocalFunctionDeclaration:
        case NodeType::TableField:
        case NodeType::LocalDeclaration:
        case NodeType::ExpressionStatement:
            break;
        }
        throw CodegenError("unsupported AST node in native pipeline");
    }

    runtime::LuaValue evaluate_constant_binary(const BinaryExpressionNode& expression) const {
        if (expression.left == nullptr || expression.right == nullptr) {
            throw CodegenError("binary expression is missing an operand");
        }

        const auto left = evaluate_constant(*expression.left);

        switch (expression.op) {
        case BinaryOperator::LogicalAnd:
            if (!left.truthy()) {
                return left;
            }
            return evaluate_constant(*expression.right);
        case BinaryOperator::LogicalOr:
            if (left.truthy()) {
                return left;
            }
            return evaluate_constant(*expression.right);
        case BinaryOperator::Equal:
        case BinaryOperator::NotEqual:
        case BinaryOperator::Less:
        case BinaryOperator::LessEqual:
        case BinaryOperator::Greater:
        case BinaryOperator::GreaterEqual:
        case BinaryOperator::Add:
        case BinaryOperator::Subtract:
        case BinaryOperator::Multiply:
        case BinaryOperator::Divide:
        case BinaryOperator::FloorDivide:
        case BinaryOperator::Modulo:
        case BinaryOperator::Power:
        case BinaryOperator::Concatenate:
        case BinaryOperator::BitwiseAnd:
        case BinaryOperator::BitwiseOr:
        case BinaryOperator::BitwiseXor:
        case BinaryOperator::ShiftLeft:
        case BinaryOperator::ShiftRight:
            break;
        }

        const auto right = evaluate_constant(*expression.right);

        switch (expression.op) {
        case BinaryOperator::Equal:
            return runtime::LuaValue::make_boolean(values_equal(left, right));
        case BinaryOperator::NotEqual:
            return runtime::LuaValue::make_boolean(!values_equal(left, right));
        case BinaryOperator::Less:
            return runtime::LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::Less));
        case BinaryOperator::LessEqual:
            return runtime::LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::LessEqual));
        case BinaryOperator::Greater:
            return runtime::LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::Greater));
        case BinaryOperator::GreaterEqual:
            return runtime::LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::GreaterEqual));
        case BinaryOperator::Add:
            if (left.type == runtime::LuaValue::Type::Number && right.type == runtime::LuaValue::Type::Number) {
                return runtime::LuaValue::make_number(left.as_number() + right.as_number());
            }
            if (left.type == runtime::LuaValue::Type::String && right.type == runtime::LuaValue::Type::String) {
                return runtime::LuaValue::make_string(left.as_string() + right.as_string());
            }
            break;
        case BinaryOperator::Subtract:
            if (left.type == runtime::LuaValue::Type::Number && right.type == runtime::LuaValue::Type::Number) {
                return runtime::LuaValue::make_number(left.as_number() - right.as_number());
            }
            break;
        case BinaryOperator::Multiply:
            if (left.type == runtime::LuaValue::Type::Number && right.type == runtime::LuaValue::Type::Number) {
                return runtime::LuaValue::make_number(left.as_number() * right.as_number());
            }
            break;
        case BinaryOperator::Divide:
            if (left.type == runtime::LuaValue::Type::Number && right.type == runtime::LuaValue::Type::Number) {
                return runtime::LuaValue::make_number(left.as_number() / right.as_number());
            }
            break;
        case BinaryOperator::FloorDivide:
        case BinaryOperator::Modulo:
        case BinaryOperator::Power:
        case BinaryOperator::Concatenate:
        case BinaryOperator::BitwiseAnd:
        case BinaryOperator::BitwiseOr:
        case BinaryOperator::BitwiseXor:
        case BinaryOperator::ShiftLeft:
        case BinaryOperator::ShiftRight:
            break;
        case BinaryOperator::LogicalAnd:
        case BinaryOperator::LogicalOr:
            break;
        }

        throw CodegenError("unsupported binary expression in native pipeline");
    }

    static bool compare_ordered(const runtime::LuaValue& left, const runtime::LuaValue& right, BinaryOperator op) {
        if (left.type == runtime::LuaValue::Type::Number && right.type == runtime::LuaValue::Type::Number) {
            switch (op) {
            case BinaryOperator::Less: return left.as_number() < right.as_number();
            case BinaryOperator::LessEqual: return left.as_number() <= right.as_number();
            case BinaryOperator::Greater: return left.as_number() > right.as_number();
            case BinaryOperator::GreaterEqual: return left.as_number() >= right.as_number();
            default: break;
            }
        }
        if (left.type == runtime::LuaValue::Type::String && right.type == runtime::LuaValue::Type::String) {
            switch (op) {
            case BinaryOperator::Less: return left.as_string() < right.as_string();
            case BinaryOperator::LessEqual: return left.as_string() <= right.as_string();
            case BinaryOperator::Greater: return left.as_string() > right.as_string();
            case BinaryOperator::GreaterEqual: return left.as_string() >= right.as_string();
            default: break;
            }
        }
        throw CodegenError("ordered comparison requires matching number or string operands");
    }

    static bool values_equal(const runtime::LuaValue& left, const runtime::LuaValue& right) {
        if (left.type != right.type) {
            return false;
        }

        switch (left.type) {
        case runtime::LuaValue::Type::Nil:
            return true;
        case runtime::LuaValue::Type::Boolean:
            return left.as_boolean() == right.as_boolean();
        case runtime::LuaValue::Type::Number:
            return left.as_number() == right.as_number();
        case runtime::LuaValue::Type::String:
            return left.as_string() == right.as_string();
        }

        return false;
    }

    runtime::LuaValue evaluate_constant_unary(const UnaryExpressionNode& expression) const {
        if (expression.operand == nullptr) {
            throw CodegenError("unary expression is missing an operand");
        }

        const auto operand = evaluate_constant(*expression.operand);
        switch (expression.op) {
        case UnaryOperator::Negate:
            if (operand.type == runtime::LuaValue::Type::Number) {
                return runtime::LuaValue::make_number(-operand.as_number());
            }
            break;
        case UnaryOperator::LogicalNot:
            return runtime::LuaValue::make_boolean(!operand.truthy());
        case UnaryOperator::Length:
        case UnaryOperator::BitwiseNot:
            break;
        }

        throw CodegenError("unsupported unary expression in native pipeline");
    }

    runtime::LuaValue evaluate_constant_group(const GroupExpressionNode& expression) const {
        if (expression.expression == nullptr) {
            throw CodegenError("group expression is missing an inner expression");
        }
        return evaluate_constant(*expression.expression);
    }

    std::vector<std::uint8_t> emit_machine_code(const ASTNode& node, const runtime::LuaValue& value) const {
        if (value.type != runtime::LuaValue::Type::Number) {
            return {};
        }
        if (node.type == NodeType::BinaryExpression) {
            const auto& binary = static_cast<const BinaryExpressionNode&>(node);
            if (binary.op == BinaryOperator::LogicalAnd ||
                binary.op == BinaryOperator::LogicalOr ||
                binary.op == BinaryOperator::Equal ||
                binary.op == BinaryOperator::NotEqual ||
                binary.op == BinaryOperator::Less ||
                binary.op == BinaryOperator::LessEqual ||
                binary.op == BinaryOperator::Greater ||
                binary.op == BinaryOperator::GreaterEqual) {
                return {};
            }
        }

        const auto number = value.as_number();
        if (number != static_cast<double>(static_cast<std::int64_t>(number))) {
            throw CodegenError("native codegen currently supports integral numbers only");
        }

        Xbyak::CodeGenerator code(64);
        emit_numeric_expression(code, node);
        code.ret();
        return std::vector<std::uint8_t>(code.getCode(), code.getCode() + code.getSize());
    }

    void emit_numeric_expression(Xbyak::CodeGenerator& code, const ASTNode& node) const {
        switch (node.type) {
        case NodeType::NumberLiteral: {
            const auto value = static_cast<const NumberLiteralNode&>(node).value;
            if (value != static_cast<double>(static_cast<std::int64_t>(value))) {
                throw CodegenError("native codegen currently supports integral numbers only");
            }
            code.mov(code.rax, static_cast<std::int64_t>(value));
            return;
        }
        case NodeType::UnaryExpression: {
            const auto& unary = static_cast<const UnaryExpressionNode&>(node);
            if (unary.operand == nullptr) {
                throw CodegenError("unary expression is missing an operand");
            }
            if (unary.op == UnaryOperator::LogicalNot) {
                throw CodegenError("boolean native machine-code emission is not supported");
            }
            emit_numeric_expression(code, *unary.operand);
            switch (unary.op) {
            case UnaryOperator::Negate:
                code.neg(code.rax);
                return;
            case UnaryOperator::LogicalNot:
                break;
            }
            break;
        }
        case NodeType::GroupExpression: {
            const auto& group = static_cast<const GroupExpressionNode&>(node);
            if (group.expression == nullptr) {
                throw CodegenError("group expression is missing an inner expression");
            }
            emit_numeric_expression(code, *group.expression);
            return;
        }
        case NodeType::BinaryExpression: {
            const auto& binary = static_cast<const BinaryExpressionNode&>(node);
            if (binary.left == nullptr || binary.right == nullptr) {
                throw CodegenError("binary expression is missing an operand");
            }
            emit_numeric_expression(code, *binary.left);
            code.push(code.rax);
            emit_numeric_expression(code, *binary.right);
            code.pop(code.rcx);
            switch (binary.op) {
            case BinaryOperator::Add:
                if (!stencil_symbol(embedded_stencils_, "moonpie_stencil_fast_add").empty()) {
                    code.nop();
                }
                code.add(code.rax, code.rcx);
                return;
            case BinaryOperator::Subtract:
                code.mov(code.rdx, code.rax);
                code.mov(code.rax, code.rcx);
                code.sub(code.rax, code.rdx);
                return;
            case BinaryOperator::Multiply:
                code.imul(code.rax, code.rcx);
                return;
            case BinaryOperator::LogicalAnd:
            case BinaryOperator::LogicalOr:
            case BinaryOperator::Equal:
            case BinaryOperator::NotEqual:
            case BinaryOperator::Less:
            case BinaryOperator::LessEqual:
            case BinaryOperator::Greater:
            case BinaryOperator::GreaterEqual:
                break;
            }
            break;
        }
        case NodeType::Identifier: {
            const auto& identifier = static_cast<const IdentifierNode&>(node);
            if (const auto it = constant_bindings_.find(identifier.name); it != constant_bindings_.end()) {
                switch (it->second.type) {
                case runtime::LuaValue::Type::Number:
                    code.mov(code.rax, static_cast<std::int64_t>(it->second.as_number()));
                    return;
                case runtime::LuaValue::Type::Nil:
                case runtime::LuaValue::Type::Boolean:
                    throw CodegenError("non-numeric native machine-code emission is not supported");
                case runtime::LuaValue::Type::String:
                    throw CodegenError("string native machine-code emission is not supported");
                }
            }
            throw CodegenError("identifier binding is not available in native emission");
        }
        case NodeType::NilLiteral:
        case NodeType::BooleanLiteral:
            throw CodegenError("non-numeric native machine-code emission is not supported");
        case NodeType::StringLiteral:
            throw CodegenError("string native machine-code emission is not supported");
        case NodeType::CallExpression:
            throw CodegenError("call native machine-code emission is not supported");
        case NodeType::Program:
        case NodeType::Block:
        case NodeType::WhileStatement:
        case NodeType::RepeatStatement:
        case NodeType::NumericForStatement:
        case NodeType::GenericForStatement:
        case NodeType::IfStatement:
        case NodeType::LabelStatement:
        case NodeType::GotoStatement:
        case NodeType::FunctionDeclaration:
        case NodeType::LocalFunctionDeclaration:
        case NodeType::LocalDeclaration:
        case NodeType::ExpressionStatement:
            break;
        }
        throw CodegenError("unsupported AST node in native emission");
    }

    static std::vector<std::uint8_t> stencil_symbol(
        const std::vector<moonpie::stencils::StencilCode>& embedded_stencils,
        const std::string& symbol_name) {
        for (const auto& stencil : embedded_stencils) {
            if (stencil.symbol_name == symbol_name) {
                return stencil.code;
            }
        }
        return {};
    }

    std::vector<std::string> used_stencils_for(const ASTNode& node) const {
        std::vector<std::string> symbols;
        if (node.type == NodeType::BinaryExpression) {
            const auto& binary = static_cast<const BinaryExpressionNode&>(node);
            if (binary.op == BinaryOperator::Add &&
                !stencil_symbol(embedded_stencils_, "moonpie_stencil_fast_add").empty()) {
                symbols.push_back("moonpie_stencil_fast_add");
            }
            if (binary.op == BinaryOperator::Multiply &&
                !stencil_symbol(embedded_stencils_, "moonpie_stencil_fast_multiply").empty()) {
                symbols.push_back("moonpie_stencil_fast_multiply");
            }
            if (binary.left != nullptr) {
                const auto left_symbols = used_stencils_for(*binary.left);
                symbols.insert(symbols.end(), left_symbols.begin(), left_symbols.end());
            }
            if (binary.right != nullptr) {
                const auto right_symbols = used_stencils_for(*binary.right);
                symbols.insert(symbols.end(), right_symbols.begin(), right_symbols.end());
            }
        } else if (node.type == NodeType::UnaryExpression) {
            const auto& unary = static_cast<const UnaryExpressionNode&>(node);
            if (unary.operand != nullptr) {
                const auto nested = used_stencils_for(*unary.operand);
                symbols.insert(symbols.end(), nested.begin(), nested.end());
            }
        } else if (node.type == NodeType::GroupExpression) {
            const auto& group = static_cast<const GroupExpressionNode&>(node);
            if (group.expression != nullptr) {
                const auto nested = used_stencils_for(*group.expression);
                symbols.insert(symbols.end(), nested.begin(), nested.end());
            }
        } else if (node.type == NodeType::CallExpression) {
            const auto& call = static_cast<const CallExpressionNode&>(node);
            if (call.callee != nullptr) {
                const auto nested = used_stencils_for(*call.callee);
                symbols.insert(symbols.end(), nested.begin(), nested.end());
            }
            for (const auto* argument : call.arguments) {
                if (argument != nullptr) {
                    const auto nested = used_stencils_for(*argument);
                    symbols.insert(symbols.end(), nested.begin(), nested.end());
                }
            }
        }

        std::sort(symbols.begin(), symbols.end());
        symbols.erase(std::unique(symbols.begin(), symbols.end()), symbols.end());
        return symbols;
    }

    std::vector<moonpie::stencils::StencilCode> embedded_stencils_;
};

} // namespace moonpie::codegen
