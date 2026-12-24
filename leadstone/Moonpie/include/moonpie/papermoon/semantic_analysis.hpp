#pragma once

#include <string>
#include <unordered_map>
#include <vector>
#include "../static_tree/ast.hpp"

namespace moonpie::papermoon {

enum class ExpressionType {
    Unknown,
    Nil,
    Boolean,
    Number,
    String
};

struct Diagnostic {
    std::string message;
    SourceSpan span {};
};

struct SymbolInfo {
    const IdentifierNode* declaration {nullptr};
};

class SemanticAnalyzer {
public:
    void analyze(const ProgramNode& program) {
        diagnostics_.clear();
        symbols_.clear();

        for (const auto& child : program.children) {
            analyze_node(*child);
        }
    }

    [[nodiscard]] bool ok() const {
        return diagnostics_.empty();
    }

    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const {
        return diagnostics_;
    }

    [[nodiscard]] const std::unordered_map<std::string, SymbolInfo>& symbols() const {
        return symbols_;
    }

private:
    std::vector<Diagnostic> diagnostics_;
    std::unordered_map<std::string, SymbolInfo> symbols_;

    void analyze_node(const ASTNode& node) {
        switch (node.type) {
        case NodeType::LocalDeclaration:
            analyze_local_declaration(static_cast<const LocalDeclarationNode&>(node));
            break;
        case NodeType::AssignmentStatement:
        case NodeType::BreakStatement:
        case NodeType::ReturnStatement:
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
        case NodeType::ExpressionStatement:
            analyze_expression_statement(static_cast<const ExpressionStatementNode&>(node));
            break;
        case NodeType::BinaryExpression:
            analyze_binary_expression(static_cast<const BinaryExpressionNode&>(node));
            break;
        case NodeType::UnaryExpression:
            analyze_unary_expression(static_cast<const UnaryExpressionNode&>(node));
            break;
        case NodeType::GroupExpression:
            analyze_group_expression(static_cast<const GroupExpressionNode&>(node));
            break;
        case NodeType::CallExpression:
            analyze_call_expression(static_cast<const CallExpressionNode&>(node));
            break;
        case NodeType::NumberLiteral:
        case NodeType::StringLiteral:
        case NodeType::NilLiteral:
        case NodeType::BooleanLiteral:
        case NodeType::Identifier:
        case NodeType::Program:
            break;
        }
    }

    void analyze_local_declaration(const LocalDeclarationNode& declaration) {
        if (declaration.name == nullptr) {
            diagnostics_.push_back({"local declaration is missing an identifier", declaration.span});
            return;
        }

        const auto [it, inserted] = symbols_.emplace(
            declaration.name->name,
            SymbolInfo{declaration.name});

        if (!inserted) {
            diagnostics_.push_back(
                {"duplicate local declaration: " + declaration.name->name, declaration.name->span});
        }

        if (declaration.initializer == nullptr) {
            diagnostics_.push_back(
                {"local declaration is missing an initializer", declaration.span});
            return;
        }

        analyze_expression(*declaration.initializer);
    }

    void analyze_expression_statement(const ExpressionStatementNode& statement) {
        if (statement.expression == nullptr) {
            diagnostics_.push_back({"expression statement is missing an expression", statement.span});
            return;
        }
        analyze_expression(*statement.expression);
    }

    void analyze_expression(const ASTNode& expression) {
        switch (expression.type) {
        case NodeType::Identifier: {
            const auto* identifier = static_cast<const IdentifierNode*>(&expression);
            if (!symbols_.contains(identifier->name)) {
                diagnostics_.push_back(
                    {"use of undeclared identifier: " + identifier->name, identifier->span});
            }
            break;
        }
        case NodeType::BinaryExpression:
            analyze_binary_expression(static_cast<const BinaryExpressionNode&>(expression));
            break;
        case NodeType::UnaryExpression:
            analyze_unary_expression(static_cast<const UnaryExpressionNode&>(expression));
            break;
        case NodeType::GroupExpression:
            analyze_group_expression(static_cast<const GroupExpressionNode&>(expression));
            break;
        case NodeType::CallExpression:
            analyze_call_expression(static_cast<const CallExpressionNode&>(expression));
            break;
        case NodeType::FunctionExpression:
        case NodeType::VarargExpression:
        case NodeType::TableConstructor:
        case NodeType::IndexExpression:
        case NodeType::MemberExpression:
            break;
        case NodeType::NumberLiteral:
        case NodeType::StringLiteral:
        case NodeType::NilLiteral:
        case NodeType::BooleanLiteral:
            break;
        case NodeType::Program:
        case NodeType::AssignmentStatement:
        case NodeType::BreakStatement:
        case NodeType::ReturnStatement:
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
            diagnostics_.push_back({"invalid expression node", expression.span});
            break;
        }
    }

    void analyze_binary_expression(const BinaryExpressionNode& expression) {
        if (expression.left == nullptr || expression.right == nullptr) {
            diagnostics_.push_back({"binary expression is missing an operand", expression.span});
            return;
        }

        analyze_expression(*expression.left);
        analyze_expression(*expression.right);

        const auto left_type = infer_expression_type(*expression.left);
        const auto right_type = infer_expression_type(*expression.right);

        switch (expression.op) {
        case BinaryOperator::LogicalOr:
        case BinaryOperator::LogicalAnd:
            return;
        case BinaryOperator::Equal:
        case BinaryOperator::NotEqual:
            if (left_type == ExpressionType::Unknown || right_type == ExpressionType::Unknown || left_type == right_type) {
                return;
            }
            diagnostics_.push_back({"comparison operator requires matching operand types", expression.span});
            return;
        case BinaryOperator::Less:
        case BinaryOperator::LessEqual:
        case BinaryOperator::Greater:
        case BinaryOperator::GreaterEqual:
            if ((left_type == ExpressionType::Number && right_type == ExpressionType::Number) ||
                (left_type == ExpressionType::String && right_type == ExpressionType::String)) {
                return;
            }
            diagnostics_.push_back({"ordered comparison requires two numbers or two strings", expression.span});
            return;
        case BinaryOperator::Add:
            if ((left_type == ExpressionType::Number && right_type == ExpressionType::Number) ||
                (left_type == ExpressionType::String && right_type == ExpressionType::String)) {
                return;
            }
            diagnostics_.push_back({"operator '+' requires two numbers or two strings", expression.span});
            return;
        case BinaryOperator::Subtract:
        case BinaryOperator::Multiply:
        case BinaryOperator::Divide:
        case BinaryOperator::FloorDivide:
        case BinaryOperator::Modulo:
        case BinaryOperator::Power:
        case BinaryOperator::BitwiseAnd:
        case BinaryOperator::BitwiseOr:
        case BinaryOperator::BitwiseXor:
        case BinaryOperator::ShiftLeft:
        case BinaryOperator::ShiftRight:
            if (left_type == ExpressionType::Number && right_type == ExpressionType::Number) {
                return;
            }
            diagnostics_.push_back({"numeric operator requires number operands", expression.span});
            return;
        case BinaryOperator::Concatenate:
            if (left_type == ExpressionType::String && right_type == ExpressionType::String) {
                return;
            }
            diagnostics_.push_back({"operator '..' currently requires string operands", expression.span});
            return;
        }
    }

    void analyze_unary_expression(const UnaryExpressionNode& expression) {
        if (expression.operand == nullptr) {
            diagnostics_.push_back({"unary expression is missing an operand", expression.span});
            return;
        }

        analyze_expression(*expression.operand);
        const auto operand_type = infer_expression_type(*expression.operand);
        switch (expression.op) {
        case UnaryOperator::Negate:
            if (operand_type != ExpressionType::Number) {
                diagnostics_.push_back({"unary '-' requires a numeric operand", expression.span});
            }
            break;
        case UnaryOperator::LogicalNot:
            break;
        case UnaryOperator::Length:
        case UnaryOperator::BitwiseNot:
            diagnostics_.push_back({"unary operator is not yet semantically modeled", expression.span});
            break;
        }
    }

    void analyze_group_expression(const GroupExpressionNode& expression) {
        if (expression.expression == nullptr) {
            diagnostics_.push_back({"group expression is missing an inner expression", expression.span});
            return;
        }
        analyze_expression(*expression.expression);
    }

    void analyze_call_expression(const CallExpressionNode& expression) {
        if (expression.callee == nullptr) {
            diagnostics_.push_back({"call expression is missing a callee", expression.span});
            return;
        }
        analyze_expression(*expression.callee);
        for (const auto* argument : expression.arguments) {
            if (argument == nullptr) {
                diagnostics_.push_back({"call expression has a missing argument", expression.span});
                continue;
            }
            analyze_expression(*argument);
        }
    }

    ExpressionType infer_expression_type(const ASTNode& expression) const {
        switch (expression.type) {
        case NodeType::NilLiteral:
            return ExpressionType::Nil;
        case NodeType::BooleanLiteral:
            return ExpressionType::Boolean;
        case NodeType::NumberLiteral:
            return ExpressionType::Number;
        case NodeType::StringLiteral:
            return ExpressionType::String;
        case NodeType::Identifier: {
            const auto* identifier = static_cast<const IdentifierNode*>(&expression);
            const auto it = symbols_.find(identifier->name);
            if (it == symbols_.end() || it->second.declaration == nullptr || it->second.declaration->parent == nullptr) {
                return ExpressionType::Unknown;
            }
            const auto* local = static_cast<const LocalDeclarationNode*>(it->second.declaration->parent);
            if (local->initializer == nullptr) {
                return ExpressionType::Unknown;
            }
            return infer_expression_type(*local->initializer);
        }
        case NodeType::UnaryExpression: {
            const auto& unary = static_cast<const UnaryExpressionNode&>(expression);
            if (unary.operand == nullptr) {
                return ExpressionType::Unknown;
            }
            switch (unary.op) {
            case UnaryOperator::Negate:
                return infer_expression_type(*unary.operand) == ExpressionType::Number
                    ? ExpressionType::Number
                    : ExpressionType::Unknown;
            case UnaryOperator::LogicalNot:
                return ExpressionType::Boolean;
            case UnaryOperator::Length:
            case UnaryOperator::BitwiseNot:
                return ExpressionType::Unknown;
            }
            return ExpressionType::Unknown;
        }
        case NodeType::GroupExpression: {
            const auto& group = static_cast<const GroupExpressionNode&>(expression);
            return group.expression == nullptr ? ExpressionType::Unknown : infer_expression_type(*group.expression);
        }
        case NodeType::CallExpression:
        case NodeType::FunctionExpression:
        case NodeType::VarargExpression:
        case NodeType::TableConstructor:
        case NodeType::TableField:
        case NodeType::IndexExpression:
        case NodeType::MemberExpression:
            return ExpressionType::Unknown;
        case NodeType::BinaryExpression: {
            const auto& binary = static_cast<const BinaryExpressionNode&>(expression);
            if (binary.left == nullptr || binary.right == nullptr) {
                return ExpressionType::Unknown;
            }
            const auto left_type = infer_expression_type(*binary.left);
            const auto right_type = infer_expression_type(*binary.right);
            switch (binary.op) {
            case BinaryOperator::LogicalOr:
                return left_type == ExpressionType::Unknown ? right_type : left_type;
            case BinaryOperator::LogicalAnd:
                return left_type == ExpressionType::Unknown ? right_type : left_type;
            case BinaryOperator::Equal:
            case BinaryOperator::NotEqual:
            case BinaryOperator::Less:
            case BinaryOperator::LessEqual:
            case BinaryOperator::Greater:
            case BinaryOperator::GreaterEqual:
                return ExpressionType::Boolean;
            case BinaryOperator::Add:
                if (left_type == ExpressionType::Number && right_type == ExpressionType::Number) {
                    return ExpressionType::Number;
                }
                if (left_type == ExpressionType::String && right_type == ExpressionType::String) {
                    return ExpressionType::String;
                }
                return ExpressionType::Unknown;
            case BinaryOperator::Subtract:
            case BinaryOperator::Multiply:
            case BinaryOperator::Divide:
            case BinaryOperator::FloorDivide:
            case BinaryOperator::Modulo:
            case BinaryOperator::Power:
            case BinaryOperator::BitwiseAnd:
            case BinaryOperator::BitwiseOr:
            case BinaryOperator::BitwiseXor:
            case BinaryOperator::ShiftLeft:
            case BinaryOperator::ShiftRight:
                return (left_type == ExpressionType::Number && right_type == ExpressionType::Number)
                    ? ExpressionType::Number
                    : ExpressionType::Unknown;
            case BinaryOperator::Concatenate:
                return (left_type == ExpressionType::String && right_type == ExpressionType::String)
                    ? ExpressionType::String
                    : ExpressionType::Unknown;
            }
            return ExpressionType::Unknown;
        }
        case NodeType::Program:
        case NodeType::AssignmentStatement:
        case NodeType::BreakStatement:
        case NodeType::ReturnStatement:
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
            return ExpressionType::Unknown;
        }
        return ExpressionType::Unknown;
    }
};

} // namespace moonpie::papermoon
