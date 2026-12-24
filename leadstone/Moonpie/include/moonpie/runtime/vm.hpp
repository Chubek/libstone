#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>
#include "../static_tree/ast.hpp"
#include "../portable/hedley.h"

namespace moonpie::runtime {

struct LuaValue {
    enum class Type {
        Nil,
        Boolean,
        Number,
        String
    };

    using Storage = std::variant<std::monostate, bool, double, std::string>;

    static LuaValue make_nil() {
        return LuaValue{Type::Nil, std::monostate{}};
    }

    static LuaValue make_boolean(bool value) {
        return LuaValue{Type::Boolean, value};
    }

    static LuaValue make_number(double value) {
        return LuaValue{Type::Number, value};
    }

    static LuaValue make_string(std::string value) {
        return LuaValue{Type::String, std::move(value)};
    }

    [[nodiscard]] bool is_nil() const {
        return type == Type::Nil;
    }

    [[nodiscard]] double as_number() const {
        if (type != Type::Number) {
            throw std::runtime_error("LuaValue is not a number");
        }
        return std::get<double>(storage);
    }

    [[nodiscard]] const std::string& as_string() const {
        if (type != Type::String) {
            throw std::runtime_error("LuaValue is not a string");
        }
        return std::get<std::string>(storage);
    }

    [[nodiscard]] bool as_boolean() const {
        if (type != Type::Boolean) {
            throw std::runtime_error("LuaValue is not a boolean");
        }
        return std::get<bool>(storage);
    }

    [[nodiscard]] bool truthy() const {
        if (type == Type::Nil) {
            return false;
        }
        if (type == Type::Boolean) {
            return std::get<bool>(storage);
        }
        return true;
    }

    Type type {Type::Nil};
    Storage storage {};
};

class RuntimeError : public std::runtime_error {
public:
    explicit RuntimeError(const std::string& message)
        : std::runtime_error(message) {}
};

class Environment {
public:
    void define(std::string name, LuaValue value) {
        values_[std::move(name)] = std::move(value);
    }

    [[nodiscard]] bool contains(const std::string& name) const {
        return values_.contains(name);
    }

    [[nodiscard]] const LuaValue& get(const std::string& name) const {
        auto it = values_.find(name);
        if (it == values_.end()) {
            throw RuntimeError("undefined variable: " + name);
        }
        return it->second;
    }

    [[nodiscard]] std::size_t size() const {
        return values_.size();
    }

private:
    std::unordered_map<std::string, LuaValue> values_;
};

class LuaVM {
public:
    void execute(const ProgramNode& program) {
        stack_.clear();
        environment_ = Environment{};

        for (const auto& child : program.children) {
            execute_node(*child);
        }
    }

    [[nodiscard]] const Environment& environment() const {
        return environment_;
    }

    [[nodiscard]] const std::vector<LuaValue>& stack() const {
        return stack_;
    }

private:
    Environment environment_;
    std::vector<LuaValue> stack_;

    static bool compare_ordered(const LuaValue& left, const LuaValue& right, BinaryOperator op) {
        if (left.type == LuaValue::Type::Number && right.type == LuaValue::Type::Number) {
            switch (op) {
            case BinaryOperator::Less: return left.as_number() < right.as_number();
            case BinaryOperator::LessEqual: return left.as_number() <= right.as_number();
            case BinaryOperator::Greater: return left.as_number() > right.as_number();
            case BinaryOperator::GreaterEqual: return left.as_number() >= right.as_number();
            default: break;
            }
        }
        if (left.type == LuaValue::Type::String && right.type == LuaValue::Type::String) {
            switch (op) {
            case BinaryOperator::Less: return left.as_string() < right.as_string();
            case BinaryOperator::LessEqual: return left.as_string() <= right.as_string();
            case BinaryOperator::Greater: return left.as_string() > right.as_string();
            case BinaryOperator::GreaterEqual: return left.as_string() >= right.as_string();
            default: break;
            }
        }
        throw RuntimeError("ordered comparison requires matching number or string operands");
    }

    static bool values_equal(const LuaValue& left, const LuaValue& right) {
        if (left.type != right.type) {
            return false;
        }

        switch (left.type) {
        case LuaValue::Type::Nil:
            return true;
        case LuaValue::Type::Boolean:
            return left.as_boolean() == right.as_boolean();
        case LuaValue::Type::Number:
            return left.as_number() == right.as_number();
        case LuaValue::Type::String:
            return left.as_string() == right.as_string();
        }

        return false;
    }

    void execute_node(const ASTNode& node) {
        switch (node.type) {
        case NodeType::LocalDeclaration:
            execute_local_declaration(static_cast<const LocalDeclarationNode&>(node));
            break;
        case NodeType::ExpressionStatement:
            execute_expression_statement(static_cast<const ExpressionStatementNode&>(node));
            break;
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
        case NodeType::FunctionExpression:
        case NodeType::VarargExpression:
        case NodeType::TableConstructor:
        case NodeType::TableField:
        case NodeType::IndexExpression:
        case NodeType::MemberExpression:
            break;
        case NodeType::BinaryExpression:
        case NodeType::UnaryExpression:
        case NodeType::GroupExpression:
        case NodeType::CallExpression:
        case NodeType::Program:
        case NodeType::Identifier:
        case NodeType::NumberLiteral:
        case NodeType::StringLiteral:
        case NodeType::NilLiteral:
        case NodeType::BooleanLiteral:
            break;
        }
    }

    void execute_local_declaration(const LocalDeclarationNode& declaration) {
        if (declaration.name == nullptr) {
            throw RuntimeError("local declaration missing name");
        }
        if (declaration.initializer == nullptr) {
            throw RuntimeError("local declaration missing initializer");
        }

        LuaValue value = evaluate_expression(*declaration.initializer);
        environment_.define(declaration.name->name, value);
        stack_.push_back(std::move(value));
    }

    void execute_expression_statement(const ExpressionStatementNode& statement) {
        if (statement.expression == nullptr) {
            throw RuntimeError("expression statement missing expression");
        }
        stack_.push_back(evaluate_expression(*statement.expression));
    }

    LuaValue evaluate_expression(const ASTNode& expression) const {
        switch (expression.type) {
        case NodeType::NumberLiteral:
            return LuaValue::make_number(static_cast<const NumberLiteralNode&>(expression).value);
        case NodeType::StringLiteral:
            return LuaValue::make_string(static_cast<const StringLiteralNode&>(expression).value);
        case NodeType::NilLiteral:
            return LuaValue::make_nil();
        case NodeType::BooleanLiteral:
            return LuaValue::make_boolean(static_cast<const BooleanLiteralNode&>(expression).value);
        case NodeType::Identifier:
            return environment_.get(static_cast<const IdentifierNode&>(expression).name);
        case NodeType::BinaryExpression:
            return evaluate_binary_expression(static_cast<const BinaryExpressionNode&>(expression));
        case NodeType::UnaryExpression:
            return evaluate_unary_expression(static_cast<const UnaryExpressionNode&>(expression));
        case NodeType::GroupExpression:
            return evaluate_group_expression(static_cast<const GroupExpressionNode&>(expression));
        case NodeType::CallExpression:
            throw RuntimeError("call expressions are not yet executable");
        case NodeType::FunctionExpression:
        case NodeType::VarargExpression:
        case NodeType::TableConstructor:
        case NodeType::IndexExpression:
        case NodeType::MemberExpression:
            throw RuntimeError("expression kind is parsed but not yet executable");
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
        throw RuntimeError("unsupported expression in runtime");
    }

    LuaValue evaluate_binary_expression(const BinaryExpressionNode& expression) const {
        if (expression.left == nullptr || expression.right == nullptr) {
            throw RuntimeError("binary expression is missing an operand");
        }

        const auto left = evaluate_expression(*expression.left);

        switch (expression.op) {
        case BinaryOperator::LogicalAnd:
            if (!left.truthy()) {
                return left;
            }
            return evaluate_expression(*expression.right);
        case BinaryOperator::LogicalOr:
            if (left.truthy()) {
                return left;
            }
            return evaluate_expression(*expression.right);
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

        const auto right = evaluate_expression(*expression.right);

        switch (expression.op) {
        case BinaryOperator::Equal:
            return LuaValue::make_boolean(values_equal(left, right));
        case BinaryOperator::NotEqual:
            return LuaValue::make_boolean(!values_equal(left, right));
        case BinaryOperator::Less:
            return LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::Less));
        case BinaryOperator::LessEqual:
            return LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::LessEqual));
        case BinaryOperator::Greater:
            return LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::Greater));
        case BinaryOperator::GreaterEqual:
            return LuaValue::make_boolean(compare_ordered(left, right, BinaryOperator::GreaterEqual));
        case BinaryOperator::Add:
            if (left.type == LuaValue::Type::Number && right.type == LuaValue::Type::Number) {
                return LuaValue::make_number(left.as_number() + right.as_number());
            }
            if (left.type == LuaValue::Type::String && right.type == LuaValue::Type::String) {
                return LuaValue::make_string(left.as_string() + right.as_string());
            }
            break;
        case BinaryOperator::Subtract:
            if (left.type == LuaValue::Type::Number && right.type == LuaValue::Type::Number) {
                return LuaValue::make_number(left.as_number() - right.as_number());
            }
            break;
        case BinaryOperator::Multiply:
            if (left.type == LuaValue::Type::Number && right.type == LuaValue::Type::Number) {
                return LuaValue::make_number(left.as_number() * right.as_number());
            }
            break;
        case BinaryOperator::Divide:
            if (left.type == LuaValue::Type::Number && right.type == LuaValue::Type::Number) {
                return LuaValue::make_number(left.as_number() / right.as_number());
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

        throw RuntimeError("unsupported operands for binary expression");
    }

    LuaValue evaluate_unary_expression(const UnaryExpressionNode& expression) const {
        if (expression.operand == nullptr) {
            throw RuntimeError("unary expression is missing an operand");
        }

        const auto operand = evaluate_expression(*expression.operand);
        switch (expression.op) {
        case UnaryOperator::Negate:
            if (operand.type == LuaValue::Type::Number) {
                return LuaValue::make_number(-operand.as_number());
            }
            break;
        case UnaryOperator::LogicalNot:
            return LuaValue::make_boolean(!operand.truthy());
        case UnaryOperator::Length:
        case UnaryOperator::BitwiseNot:
            break;
        }

        throw RuntimeError("unsupported operand for unary expression");
    }

    LuaValue evaluate_group_expression(const GroupExpressionNode& expression) const {
        if (expression.expression == nullptr) {
            throw RuntimeError("group expression is missing an inner expression");
        }
        return evaluate_expression(*expression.expression);
    }
};

} // namespace moonpie::runtime
