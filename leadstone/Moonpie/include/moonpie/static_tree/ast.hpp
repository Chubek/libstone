#pragma once

#include <cstdint>
#include <memory>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <brigand/brigand.hpp>
#include <frozen/map.h>
#include <frozen/string.h>
#include <ctre.hpp>
#include "../portable/hedley.h"

namespace moonpie {

struct SourcePosition {
    std::size_t offset {0};
    std::size_t line {1};
    std::size_t column {1};
};

struct SourceSpan {
    SourcePosition begin {};
    SourcePosition end {};
};

enum class NodeType {
    Program,
    LocalDeclaration,
    AssignmentStatement,
    BreakStatement,
    ReturnStatement,
    ExpressionStatement,
    Block,
    WhileStatement,
    RepeatStatement,
    NumericForStatement,
    GenericForStatement,
    IfStatement,
    LabelStatement,
    GotoStatement,
    FunctionDeclaration,
    LocalFunctionDeclaration,
    FunctionExpression,
    Identifier,
    NilLiteral,
    BooleanLiteral,
    NumberLiteral,
    StringLiteral,
    VarargExpression,
    TableConstructor,
    TableField,
    IndexExpression,
    MemberExpression,
    BinaryExpression,
    UnaryExpression,
    GroupExpression,
    CallExpression
};

enum class BinaryOperator {
    LogicalOr,
    LogicalAnd,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Add,
    Subtract,
    Multiply,
    Divide,
    FloorDivide,
    Modulo,
    Power,
    Concatenate,
    BitwiseAnd,
    BitwiseOr,
    BitwiseXor,
    ShiftLeft,
    ShiftRight
};

enum class UnaryOperator {
    Negate,
    LogicalNot,
    Length,
    BitwiseNot
};

struct ASTNode {
    explicit ASTNode(NodeType node_type, SourceSpan node_span = {})
        : type(node_type), span(node_span) {}

    virtual ~ASTNode() = default;

    NodeType type;
    SourceSpan span;
    ASTNode* parent {nullptr};
    std::vector<std::unique_ptr<ASTNode>> children;

    template <typename T, typename... Args>
    T* append_child(Args&&... args) {
        auto child = std::make_unique<T>(std::forward<Args>(args)...);
        child->parent = this;
        auto* raw = child.get();
        children.push_back(std::move(child));
        return raw;
    }
};

struct IdentifierNode final : ASTNode {
    explicit IdentifierNode(std::string identifier_name, SourceSpan node_span = {})
        : ASTNode(NodeType::Identifier, node_span), name(std::move(identifier_name)) {}

    std::string name;
};

struct NilLiteralNode final : ASTNode {
    explicit NilLiteralNode(SourceSpan node_span = {})
        : ASTNode(NodeType::NilLiteral, node_span) {}
};

struct BooleanLiteralNode final : ASTNode {
    explicit BooleanLiteralNode(bool literal_value, SourceSpan node_span = {})
        : ASTNode(NodeType::BooleanLiteral, node_span), value(literal_value) {}

    bool value {false};
};

struct NumberLiteralNode final : ASTNode {
    explicit NumberLiteralNode(double literal_value, SourceSpan node_span = {})
        : ASTNode(NodeType::NumberLiteral, node_span), value(literal_value) {}

    double value {0.0};
};

struct StringLiteralNode final : ASTNode {
    explicit StringLiteralNode(std::string literal_value, SourceSpan node_span = {})
        : ASTNode(NodeType::StringLiteral, node_span), value(std::move(literal_value)) {}

    std::string value;
};

struct VarargExpressionNode final : ASTNode {
    explicit VarargExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::VarargExpression, node_span) {}
};

struct TableFieldNode final : ASTNode {
    enum class Kind {
        Value,
        Named,
        Indexed
    };

    explicit TableFieldNode(Kind field_kind = Kind::Value, SourceSpan node_span = {})
        : ASTNode(NodeType::TableField, node_span), kind(field_kind) {}

    Kind kind {Kind::Value};
    IdentifierNode* name {nullptr};
    ASTNode* key {nullptr};
    ASTNode* value {nullptr};
};

struct TableConstructorNode final : ASTNode {
    explicit TableConstructorNode(SourceSpan node_span = {})
        : ASTNode(NodeType::TableConstructor, node_span) {}

    std::vector<TableFieldNode*> fields;
};

struct IndexExpressionNode final : ASTNode {
    explicit IndexExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::IndexExpression, node_span) {}

    ASTNode* table {nullptr};
    ASTNode* index {nullptr};
};

struct MemberExpressionNode final : ASTNode {
    explicit MemberExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::MemberExpression, node_span) {}

    ASTNode* table {nullptr};
    IdentifierNode* member {nullptr};
};

struct BinaryExpressionNode final : ASTNode {
    explicit BinaryExpressionNode(BinaryOperator binary_operator, SourceSpan node_span = {})
        : ASTNode(NodeType::BinaryExpression, node_span), op(binary_operator) {}

    BinaryOperator op {BinaryOperator::Add};
    ASTNode* left {nullptr};
    ASTNode* right {nullptr};
};

struct UnaryExpressionNode final : ASTNode {
    explicit UnaryExpressionNode(UnaryOperator unary_operator, SourceSpan node_span = {})
        : ASTNode(NodeType::UnaryExpression, node_span), op(unary_operator) {}

    UnaryOperator op {UnaryOperator::Negate};
    ASTNode* operand {nullptr};
};

struct GroupExpressionNode final : ASTNode {
    explicit GroupExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::GroupExpression, node_span) {}

    ASTNode* expression {nullptr};
};

struct LocalDeclarationNode final : ASTNode {
    explicit LocalDeclarationNode(SourceSpan node_span = {})
        : ASTNode(NodeType::LocalDeclaration, node_span) {}

    IdentifierNode* name {nullptr};
    ASTNode* initializer {nullptr};
    std::vector<IdentifierNode*> names;
    std::vector<ASTNode*> initializers;
};

struct AssignmentStatementNode final : ASTNode {
    explicit AssignmentStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::AssignmentStatement, node_span) {}

    std::vector<ASTNode*> variables;
    std::vector<ASTNode*> values;
};

struct BreakStatementNode final : ASTNode {
    explicit BreakStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::BreakStatement, node_span) {}
};

struct ReturnStatementNode final : ASTNode {
    explicit ReturnStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::ReturnStatement, node_span) {}

    std::vector<ASTNode*> values;
};

struct ExpressionStatementNode final : ASTNode {
    explicit ExpressionStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::ExpressionStatement, node_span) {}

    ASTNode* expression {nullptr};
};

struct BlockNode final : ASTNode {
    explicit BlockNode(SourceSpan node_span = {})
        : ASTNode(NodeType::Block, node_span) {}
};

struct WhileStatementNode final : ASTNode {
    explicit WhileStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::WhileStatement, node_span) {}

    ASTNode* condition {nullptr};
    BlockNode* body {nullptr};
};

struct RepeatStatementNode final : ASTNode {
    explicit RepeatStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::RepeatStatement, node_span) {}

    BlockNode* body {nullptr};
    ASTNode* condition {nullptr};
};

struct NumericForStatementNode final : ASTNode {
    explicit NumericForStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::NumericForStatement, node_span) {}

    IdentifierNode* variable {nullptr};
    ASTNode* initial {nullptr};
    ASTNode* limit {nullptr};
    ASTNode* step {nullptr};
    BlockNode* body {nullptr};
};

struct GenericForStatementNode final : ASTNode {
    explicit GenericForStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::GenericForStatement, node_span) {}

    std::vector<IdentifierNode*> variables;
    std::vector<ASTNode*> iterators;
    BlockNode* body {nullptr};
};

struct IfStatementNode final : ASTNode {
    explicit IfStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::IfStatement, node_span) {}

    struct Clause {
        ASTNode* condition {nullptr};
        BlockNode* body {nullptr};
    };

    std::vector<Clause> clauses;
    BlockNode* else_body {nullptr};
};

struct LabelStatementNode final : ASTNode {
    explicit LabelStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::LabelStatement, node_span) {}

    IdentifierNode* name {nullptr};
};

struct GotoStatementNode final : ASTNode {
    explicit GotoStatementNode(SourceSpan node_span = {})
        : ASTNode(NodeType::GotoStatement, node_span) {}

    IdentifierNode* target {nullptr};
};

struct FunctionDeclarationNode final : ASTNode {
    explicit FunctionDeclarationNode(SourceSpan node_span = {})
        : ASTNode(NodeType::FunctionDeclaration, node_span) {}

    IdentifierNode* name {nullptr};
    BlockNode* body {nullptr};
    std::vector<IdentifierNode*> parameters;
    bool has_varargs {false};
};

struct LocalFunctionDeclarationNode final : ASTNode {
    explicit LocalFunctionDeclarationNode(SourceSpan node_span = {})
        : ASTNode(NodeType::LocalFunctionDeclaration, node_span) {}

    IdentifierNode* name {nullptr};
    BlockNode* body {nullptr};
    std::vector<IdentifierNode*> parameters;
    bool has_varargs {false};
};

struct FunctionExpressionNode final : ASTNode {
    explicit FunctionExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::FunctionExpression, node_span) {}

    BlockNode* body {nullptr};
    std::vector<IdentifierNode*> parameters;
    bool has_varargs {false};
};

struct CallExpressionNode final : ASTNode {
    explicit CallExpressionNode(SourceSpan node_span = {})
        : ASTNode(NodeType::CallExpression, node_span) {}

    ASTNode* callee {nullptr};
    std::vector<ASTNode*> arguments;
    IdentifierNode* method_name {nullptr};
    bool uses_self_syntax {false};
};

struct ProgramNode final : ASTNode {
    explicit ProgramNode(SourceSpan node_span = {})
        : ASTNode(NodeType::Program, node_span) {}
};

constexpr auto lua_keywords = frozen::make_map(std::array{
    std::pair{frozen::string{"and"}, 1},
    std::pair{frozen::string{"break"}, 2},
    std::pair{frozen::string{"do"}, 3},
    std::pair{frozen::string{"else"}, 4},
    std::pair{frozen::string{"elseif"}, 5},
    std::pair{frozen::string{"end"}, 6},
    std::pair{frozen::string{"false"}, 7},
    std::pair{frozen::string{"for"}, 8},
    std::pair{frozen::string{"function"}, 9},
    std::pair{frozen::string{"if"}, 10},
    std::pair{frozen::string{"in"}, 11},
    std::pair{frozen::string{"local"}, 12},
    std::pair{frozen::string{"nil"}, 13},
    std::pair{frozen::string{"not"}, 14},
    std::pair{frozen::string{"or"}, 15},
    std::pair{frozen::string{"repeat"}, 16},
    std::pair{frozen::string{"return"}, 17},
    std::pair{frozen::string{"then"}, 18},
    std::pair{frozen::string{"true"}, 19},
    std::pair{frozen::string{"until"}, 20},
    std::pair{frozen::string{"while"}, 21}
});

} // namespace moonpie
