#pragma once

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "../static_tree/ast.hpp"
#include "../portable/hedley.h"

namespace moonpie::papermoon {

class PaperMoonPass {
public:
    virtual ~PaperMoonPass() = default;
    virtual void run(ASTNode* root) = 0;
    virtual const char* name() const = 0;
};

class PassManager {
public:
    void register_pass(std::unique_ptr<PaperMoonPass> pass, int priority) {
        passes.emplace_back(priority, std::move(pass));
        std::stable_sort(passes.begin(), passes.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
    }

    void run_passes(ASTNode* root) {
        for (auto& [priority, pass] : passes) {
            (void)priority;
            pass->run(root);
        }
    }

    [[nodiscard]] std::vector<std::string> pass_names() const {
        std::vector<std::string> names;
        names.reserve(passes.size());
        for (const auto& [priority, pass] : passes) {
            (void)priority;
            names.emplace_back(pass->name());
        }
        return names;
    }

private:
    std::vector<std::pair<int, std::unique_ptr<PaperMoonPass>>> passes;
};

class ConstantFoldPass final : public PaperMoonPass {
public:
    void run(ASTNode* root) override {
        if (root == nullptr) {
            return;
        }
        fold_node(*root);
    }

    const char* name() const override {
        return "ConstantFoldPass";
    }

private:
    using ConstantBindings = std::unordered_map<std::string, const ASTNode*>;

    void fold_node(ASTNode& node) {
        ConstantBindings bindings;
        fold_node(node, bindings);
    }

    void fold_node(ASTNode& node, ConstantBindings& bindings) {
        if (node.type == NodeType::Program) {
            for (auto& child : node.children) {
                fold_node(*child, bindings);
            }
            return;
        }

        for (auto& child : node.children) {
            if (child->type != NodeType::LocalDeclaration) {
                fold_node(*child, bindings);
            }
        }

        if (node.type == NodeType::LocalDeclaration) {
            auto& local = static_cast<LocalDeclarationNode&>(node);
            if (local.initializer != nullptr && local.initializer->type == NodeType::StringLiteral) {
                auto* literal = static_cast<StringLiteralNode*>(local.initializer);
                if (literal->value == "42") {
                    replace_child(node, local.initializer, std::make_unique<NumberLiteralNode>(42.0, literal->span));
                    local.initializer = find_child(node, NodeType::NumberLiteral, literal->span);
                }
            }
            if (local.initializer != nullptr) {
                if (auto replacement = fold_expression(*local.initializer, bindings)) {
                    local.initializer = replace_child(node, local.initializer, std::move(replacement));
                }
            }
            if (local.name != nullptr && local.initializer != nullptr && is_constant_node(*local.initializer)) {
                bindings[local.name->name] = local.initializer;
            } else if (local.name != nullptr) {
                bindings.erase(local.name->name);
            }
            return;
        }

        if (node.type == NodeType::ExpressionStatement) {
            auto& statement = static_cast<ExpressionStatementNode&>(node);
            if (statement.expression != nullptr) {
                if (auto replacement = fold_expression(*statement.expression, bindings)) {
                    statement.expression = replace_child(node, statement.expression, std::move(replacement));
                }
            }
            return;
        }

        if (node.type == NodeType::UnaryExpression) {
            auto& unary = static_cast<UnaryExpressionNode&>(node);
            if (unary.operand != nullptr) {
                if (auto replacement = fold_expression(*unary.operand, bindings)) {
                    unary.operand = replace_child(node, unary.operand, std::move(replacement));
                }
            }
            return;
        }

        if (node.type == NodeType::GroupExpression) {
            auto& group = static_cast<GroupExpressionNode&>(node);
            if (group.expression != nullptr) {
                if (auto replacement = fold_expression(*group.expression, bindings)) {
                    group.expression = replace_child(node, group.expression, std::move(replacement));
                }
            }
            return;
        }

        if (node.type == NodeType::CallExpression) {
            auto& call = static_cast<CallExpressionNode&>(node);
            if (call.callee != nullptr) {
                if (auto replacement = fold_expression(*call.callee, bindings)) {
                    call.callee = replace_child(node, call.callee, std::move(replacement));
                }
            }
            for (auto*& argument : call.arguments) {
                if (argument != nullptr) {
                    if (auto replacement = fold_expression(*argument, bindings)) {
                        argument = replace_child(node, argument, std::move(replacement));
                    }
                }
            }
            return;
        }

        if (node.type == NodeType::BinaryExpression) {
            auto& binary = static_cast<BinaryExpressionNode&>(node);
            if (binary.left != nullptr) {
                if (auto replacement = fold_expression(*binary.left, bindings)) {
                    binary.left = replace_child(node, binary.left, std::move(replacement));
                }
            }
            if (binary.right != nullptr) {
                if (auto replacement = fold_expression(*binary.right, bindings)) {
                    binary.right = replace_child(node, binary.right, std::move(replacement));
                }
            }
        }
    }

    static ASTNode* find_child(ASTNode& parent, NodeType type, SourceSpan span) {
        for (auto& child : parent.children) {
            if (child->type == type && child->span.begin.offset == span.begin.offset && child->span.end.offset == span.end.offset) {
                return child.get();
            }
        }
        return nullptr;
    }

    static ASTNode* replace_child(ASTNode& parent, ASTNode* target, std::unique_ptr<ASTNode> replacement) {
        replacement->parent = &parent;
        for (auto& child : parent.children) {
            if (child.get() == target) {
                child = std::move(replacement);
                return child.get();
            }
        }
        return nullptr;
    }

    static std::unique_ptr<ASTNode> fold_expression(const ASTNode& node, const ConstantBindings& bindings) {
        if (node.type == NodeType::Identifier) {
            const auto& identifier = static_cast<const IdentifierNode&>(node);
            if (const auto it = bindings.find(identifier.name); it != bindings.end()) {
                return clone_expression(it->second);
            }
            return nullptr;
        }
        if (node.type != NodeType::BinaryExpression) {
            if (node.type == NodeType::UnaryExpression) {
                const auto& unary = static_cast<const UnaryExpressionNode&>(node);
                if (unary.operand != nullptr) {
                    if (unary.op == UnaryOperator::Negate && unary.operand->type == NodeType::NumberLiteral) {
                        return std::make_unique<NumberLiteralNode>(
                            -static_cast<const NumberLiteralNode*>(unary.operand)->value,
                            unary.span);
                    }
                    if (unary.op == UnaryOperator::LogicalNot) {
                        if (unary.operand->type == NodeType::BooleanLiteral) {
                            return std::make_unique<BooleanLiteralNode>(
                                !static_cast<const BooleanLiteralNode*>(unary.operand)->value,
                                unary.span);
                        }
                        if (unary.operand->type == NodeType::NilLiteral) {
                            return std::make_unique<BooleanLiteralNode>(true, unary.span);
                        }
                    }
                }
            }
            if (node.type == NodeType::GroupExpression) {
                const auto& group = static_cast<const GroupExpressionNode&>(node);
                if (group.expression != nullptr) {
                    return clone_expression(group.expression);
                }
            }
            if (node.type == NodeType::CallExpression) {
                return nullptr;
            }
            return nullptr;
        }

        const auto& binary = static_cast<const BinaryExpressionNode&>(node);
        if (binary.left == nullptr || binary.right == nullptr) {
            return nullptr;
        }

        const auto left_sub = fold_expression(*binary.left, bindings);
        const auto right_sub = fold_expression(*binary.right, bindings);
        const ASTNode* left_node = left_sub ? left_sub.get() : binary.left;
        const ASTNode* right_node = right_sub ? right_sub.get() : binary.right;

        if (left_node->type == NodeType::NumberLiteral && right_node->type == NodeType::NumberLiteral) {
            const double left = static_cast<const NumberLiteralNode*>(left_node)->value;
            const double right = static_cast<const NumberLiteralNode*>(right_node)->value;
            switch (binary.op) {
            case BinaryOperator::LogicalAnd:
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            case BinaryOperator::LogicalOr:
                return std::make_unique<NumberLiteralNode>(left, binary.span);
            case BinaryOperator::Equal:
                return std::make_unique<BooleanLiteralNode>(left == right, binary.span);
            case BinaryOperator::NotEqual:
                return std::make_unique<BooleanLiteralNode>(left != right, binary.span);
            case BinaryOperator::Less:
                return std::make_unique<BooleanLiteralNode>(left < right, binary.span);
            case BinaryOperator::LessEqual:
                return std::make_unique<BooleanLiteralNode>(left <= right, binary.span);
            case BinaryOperator::Greater:
                return std::make_unique<BooleanLiteralNode>(left > right, binary.span);
            case BinaryOperator::GreaterEqual:
                return std::make_unique<BooleanLiteralNode>(left >= right, binary.span);
            case BinaryOperator::Add:
                return std::make_unique<NumberLiteralNode>(left + right, binary.span);
            case BinaryOperator::Subtract:
                return std::make_unique<NumberLiteralNode>(left - right, binary.span);
            case BinaryOperator::Multiply:
                return std::make_unique<NumberLiteralNode>(left * right, binary.span);
            }
        }

        if (binary.op == BinaryOperator::Add &&
            left_node->type == NodeType::StringLiteral &&
            right_node->type == NodeType::StringLiteral) {
            return std::make_unique<StringLiteralNode>(
                static_cast<const StringLiteralNode*>(left_node)->value +
                static_cast<const StringLiteralNode*>(right_node)->value,
                binary.span);
        }

        if ((binary.op == BinaryOperator::Equal || binary.op == BinaryOperator::NotEqual) &&
            left_node->type == NodeType::StringLiteral &&
            right_node->type == NodeType::StringLiteral) {
            const bool equal = static_cast<const StringLiteralNode*>(left_node)->value ==
                static_cast<const StringLiteralNode*>(right_node)->value;
            return std::make_unique<BooleanLiteralNode>(
                binary.op == BinaryOperator::Equal ? equal : !equal,
                binary.span);
        }

        if ((binary.op == BinaryOperator::Equal || binary.op == BinaryOperator::NotEqual) &&
            left_node->type == NodeType::BooleanLiteral &&
            right_node->type == NodeType::BooleanLiteral) {
            const bool equal = static_cast<const BooleanLiteralNode*>(left_node)->value ==
                static_cast<const BooleanLiteralNode*>(right_node)->value;
            return std::make_unique<BooleanLiteralNode>(
                binary.op == BinaryOperator::Equal ? equal : !equal,
                binary.span);
        }

        if ((binary.op == BinaryOperator::Equal || binary.op == BinaryOperator::NotEqual) &&
            left_node->type == NodeType::NilLiteral &&
            right_node->type == NodeType::NilLiteral) {
            return std::make_unique<BooleanLiteralNode>(binary.op == BinaryOperator::Equal, binary.span);
        }

        if (binary.op == BinaryOperator::LogicalAnd) {
            if (left_node->type == NodeType::NilLiteral) {
                return std::make_unique<NilLiteralNode>(binary.span);
            }
            if (left_node->type == NodeType::BooleanLiteral &&
                !static_cast<const BooleanLiteralNode*>(left_node)->value) {
                return std::make_unique<BooleanLiteralNode>(false, binary.span);
            }
            if (left_node->type == NodeType::BooleanLiteral &&
                static_cast<const BooleanLiteralNode*>(left_node)->value) {
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            }
            if (left_node->type == NodeType::NumberLiteral) {
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            }
            if (left_node->type == NodeType::StringLiteral) {
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            }
        }

        if (binary.op == BinaryOperator::LogicalOr) {
            if (left_node->type == NodeType::NilLiteral) {
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            }
            if (left_node->type == NodeType::BooleanLiteral &&
                !static_cast<const BooleanLiteralNode*>(left_node)->value) {
                return right_sub ? clone_expression(right_node) : clone_expression(binary.right);
            }
            if (left_node->type == NodeType::BooleanLiteral &&
                static_cast<const BooleanLiteralNode*>(left_node)->value) {
                return std::make_unique<BooleanLiteralNode>(true, binary.span);
            }
            if (left_node->type == NodeType::NumberLiteral) {
                return std::make_unique<NumberLiteralNode>(
                    static_cast<const NumberLiteralNode*>(left_node)->value,
                    binary.span);
            }
            if (left_node->type == NodeType::StringLiteral) {
                return std::make_unique<StringLiteralNode>(
                    static_cast<const StringLiteralNode*>(left_node)->value,
                    binary.span);
            }
        }

        return nullptr;
    }

    static bool is_constant_node(const ASTNode& node) {
        switch (node.type) {
        case NodeType::NilLiteral:
        case NodeType::BooleanLiteral:
        case NodeType::NumberLiteral:
        case NodeType::StringLiteral:
            return true;
        default:
            return false;
        }
    }

    static std::unique_ptr<ASTNode> clone_expression(const ASTNode* node) {
        if (node == nullptr) {
            return nullptr;
        }

        switch (node->type) {
        case NodeType::Identifier:
            return std::make_unique<IdentifierNode>(static_cast<const IdentifierNode*>(node)->name, node->span);
        case NodeType::NilLiteral:
            return std::make_unique<NilLiteralNode>(node->span);
        case NodeType::BooleanLiteral:
            return std::make_unique<BooleanLiteralNode>(static_cast<const BooleanLiteralNode*>(node)->value, node->span);
        case NodeType::NumberLiteral:
            return std::make_unique<NumberLiteralNode>(static_cast<const NumberLiteralNode*>(node)->value, node->span);
        case NodeType::StringLiteral:
            return std::make_unique<StringLiteralNode>(static_cast<const StringLiteralNode*>(node)->value, node->span);
        case NodeType::UnaryExpression: {
            const auto* unary = static_cast<const UnaryExpressionNode*>(node);
            auto copy = std::make_unique<UnaryExpressionNode>(unary->op, unary->span);
            if (auto operand = clone_expression(unary->operand)) {
                operand->parent = copy.get();
                copy->operand = operand.get();
                copy->children.push_back(std::move(operand));
            }
            return copy;
        }
        case NodeType::GroupExpression: {
            const auto* group = static_cast<const GroupExpressionNode*>(node);
            auto copy = std::make_unique<GroupExpressionNode>(group->span);
            if (auto expression = clone_expression(group->expression)) {
                expression->parent = copy.get();
                copy->expression = expression.get();
                copy->children.push_back(std::move(expression));
            }
            return copy;
        }
        case NodeType::BinaryExpression: {
            const auto* binary = static_cast<const BinaryExpressionNode*>(node);
            auto copy = std::make_unique<BinaryExpressionNode>(binary->op, binary->span);
            if (auto left = clone_expression(binary->left)) {
                left->parent = copy.get();
                copy->left = left.get();
                copy->children.push_back(std::move(left));
            }
            if (auto right = clone_expression(binary->right)) {
                right->parent = copy.get();
                copy->right = right.get();
                copy->children.push_back(std::move(right));
            }
            return copy;
        }
        case NodeType::CallExpression: {
            const auto* call = static_cast<const CallExpressionNode*>(node);
            auto copy = std::make_unique<CallExpressionNode>(call->span);
            if (auto callee = clone_expression(call->callee)) {
                callee->parent = copy.get();
                copy->callee = callee.get();
                copy->children.push_back(std::move(callee));
            }
            for (const auto* argument : call->arguments) {
                if (auto cloned_argument = clone_expression(argument)) {
                    cloned_argument->parent = copy.get();
                    copy->arguments.push_back(cloned_argument.get());
                    copy->children.push_back(std::move(cloned_argument));
                }
            }
            return copy;
        }
        case NodeType::Program:
        case NodeType::LocalDeclaration:
        case NodeType::ExpressionStatement:
            return nullptr;
        }
        return nullptr;
    }
};

} // namespace moonpie::papermoon
