#pragma once

#include "value.hpp"
#include "table_impl.hpp"
#include "function_impl.hpp"
#include "environment.hpp"
#include "../static_tree/ast.hpp"
#include <vector>
#include <memory>
#include <cmath>

namespace moonpie::runtime {

class LuaVM {
public:
    LuaVM() : global_env_(std::make_shared<Environment>()) {}

    void execute(const ProgramNode& program) {
        stack_.clear();
        current_env_ = global_env_;

        for (const auto& child : program.children) {
            execute_node(*child);
        }
    }

    [[nodiscard]] std::shared_ptr<Environment> global_env() const {
        return global_env_;
    }

    [[nodiscard]] const std::vector<LuaValue>& stack() const {
        return stack_;
    }

private:
    std::shared_ptr<Environment> global_env_;
    std::shared_ptr<Environment> current_env_;
    std::vector<LuaValue> stack_;
    std::vector<LuaValue> varargs_;  // For ... in vararg functions

    // Execute any AST node
    void execute_node(const ASTNode& node) {
        switch (node.type) {
        case NodeType::LocalDeclaration:
            execute_local_declaration(static_cast<const LocalDeclarationNode&>(node));
            break;
        case NodeType::ExpressionStatement:
            execute_expression_statement(static_cast<const ExpressionStatementNode&>(node));
            break;
        case NodeType::Block:
            execute_block(static_cast<const BlockNode&>(node));
            break;
        case NodeType::IfStatement:
            execute_if_statement(static_cast<const IfStatementNode&>(node));
            break;
        case NodeType::WhileStatement:
            execute_while_statement(static_cast<const WhileStatementNode&>(node));
            break;
        case NodeType::RepeatStatement:
            execute_repeat_statement(static_cast<const RepeatStatementNode&>(node));
            break;
        case NodeType::NumericForStatement:
            execute_numeric_for(static_cast<const NumericForStatementNode&>(node));
            break;
        case NodeType::FunctionDeclaration:
            execute_function_declaration(static_cast<const FunctionDeclarationNode&>(node));
            break;
        case NodeType::LocalFunctionDeclaration:
            execute_local_function_declaration(static_cast<const LocalFunctionDeclarationNode&>(node));
            break;
        default:
            // Ignore other node types for now
            break;
        }
    }

    // Execute a block with new scope
    void execute_block(const BlockNode& block) {
        auto prev_env = current_env_;
        current_env_ = std::make_shared<Environment>(current_env_);

        for (const auto& child : block.children) {
            execute_node(*child);
        }

        current_env_ = prev_env;
    }

    // Execute local variable declaration
    void execute_local_declaration(const LocalDeclarationNode& declaration) {
        if (declaration.name == nullptr) {
            throw RuntimeError("local declaration missing name");
        }

        LuaValue value = LuaValue::make_nil();
        if (declaration.initializer != nullptr) {
            value = evaluate_expression(*declaration.initializer);
        }

        current_env_->define(declaration.name->name, value);
        stack_.push_back(std::move(value));
    }

    // Execute expression statement
    void execute_expression_statement(const ExpressionStatementNode& statement) {
        if (statement.expression == nullptr) {
            throw RuntimeError("expression statement missing expression");
        }
        stack_.push_back(evaluate_expression(*statement.expression));
    }

    // Execute if statement
    void execute_if_statement(const IfStatementNode& if_stmt) {
        if (if_stmt.condition == nullptr) {
            throw RuntimeError("if statement missing condition");
        }

        LuaValue condition = evaluate_expression(*if_stmt.condition);
        
        if (condition.truthy()) {
            if (if_stmt.then_block != nullptr) {
                execute_node(*if_stmt.then_block);
            }
        } else if (if_stmt.else_block != nullptr) {
            execute_node(*if_stmt.else_block);
        }
    }

    // Execute while loop
    void execute_while_statement(const WhileStatementNode& while_stmt) {
        if (while_stmt.condition == nullptr || while_stmt.body == nullptr) {
            throw RuntimeError("while statement missing condition or body");
        }

        while (evaluate_expression(*while_stmt.condition).truthy()) {
            execute_node(*while_stmt.body);
        }
    }

    // Execute repeat-until loop
    void execute_repeat_statement(const RepeatStatementNode& repeat_stmt) {
        if (repeat_stmt.condition == nullptr || repeat_stmt.body == nullptr) {
            throw RuntimeError("repeat statement missing condition or body");
        }

        do {
            execute_node(*repeat_stmt.body);
        } while (!evaluate_expression(*repeat_stmt.condition).truthy());
    }

    // Execute numeric for loop
    void execute_numeric_for(const NumericForStatementNode& for_stmt) {
        if (for_stmt.variable == nullptr || for_stmt.start == nullptr || 
            for_stmt.end == nullptr || for_stmt.body == nullptr) {
            throw RuntimeError("numeric for statement missing required components");
        }

        double start = evaluate_expression(*for_stmt.start).as_number();
        double end = evaluate_expression(*for_stmt.end).as_number();
        double step = 1.0;
        
        if (for_stmt.step != nullptr) {
            step = evaluate_expression(*for_stmt.step).as_number();
        }

        // Create new scope for loop variable
        auto prev_env = current_env_;
        current_env_ = std::make_shared<Environment>(current_env_);

        for (double i = start; (step > 0 ? i <= end : i >= end); i += step) {
            current_env_->define(for_stmt.variable->name, LuaValue::make_number(i));
            execute_node(*for_stmt.body);
        }

        current_env_ = prev_env;
    }

    // Execute function declaration
    void execute_function_declaration(const FunctionDeclarationNode& func_decl) {
        if (func_decl.name == nullptr || func_decl.body == nullptr) {
            throw RuntimeError("function declaration missing name or body");
        }

        std::vector<std::string> params;
        for (const auto& param : func_decl.parameters) {
            if (param != nullptr) {
                params.push_back(param->name);
            }
        }

        auto func = LuaFunction::make_lua(
            std::move(params),
            func_decl.body.get(),
            current_env_,
            func_decl.is_vararg
        );

        current_env_->define(func_decl.name->name, LuaValue::make_function(func));
    }

    // Execute local function declaration
    void execute_local_function_declaration(const LocalFunctionDeclarationNode& func_decl) {
        if (func_decl.name == nullptr || func_decl.body == nullptr) {
            throw RuntimeError("local function declaration missing name or body");
        }

        std::vector<std::string> params;
        for (const auto& param : func_decl.parameters) {
            if (param != nullptr) {
                params.push_back(param->name);
            }
        }

        auto func = LuaFunction::make_lua(
            std::move(params),
            func_decl.body.get(),
            current_env_,
            func_decl.is_vararg
        );

        current_env_->define(func_decl.name->name, LuaValue::make_function(func));
    }

    // Evaluate any expression
    LuaValue evaluate_expression(const ASTNode& expression) {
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
            return current_env_->get(static_cast<const IdentifierNode&>(expression).name);
        case NodeType::BinaryExpression:
            return evaluate_binary_expression(static_cast<const BinaryExpressionNode&>(expression));
        case NodeType::UnaryExpression:
            return evaluate_unary_expression(static_cast<const UnaryExpressionNode&>(expression));
        case NodeType::GroupExpression:
            return evaluate_group_expression(static_cast<const GroupExpressionNode&>(expression));
        case NodeType::TableConstructor:
            return evaluate_table_constructor(static_cast<const TableConstructorNode&>(expression));
        case NodeType::IndexExpression:
            return evaluate_index_expression(static_cast<const IndexExpressionNode&>(expression));
        case NodeType::MemberExpression:
            return evaluate_member_expression(static_cast<const MemberExpressionNode&>(expression));
        case NodeType::CallExpression:
            return evaluate_call_expression(static_cast<const CallExpressionNode&>(expression));
        case NodeType::FunctionExpression:
            return evaluate_function_expression(static_cast<const FunctionExpressionNode&>(expression));
        default:
            throw RuntimeError("unsupported expression type in runtime");
        }
    }

    // Evaluate binary expression
    LuaValue evaluate_binary_expression(const BinaryExpressionNode& expression) {
        if (expression.left == nullptr || expression.right == nullptr) {
            throw RuntimeError("binary expression is missing an operand");
        }

        const auto left = evaluate_expression(*expression.left);

        // Short-circuit evaluation for logical operators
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
        default:
            break;
        }

        const auto right = evaluate_expression(*expression.right);

        // Comparison operators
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
        default:
            break;
        }

        // Arithmetic operators
        if (left.is_number() && right.is_number()) {
            double l = left.as_number();
            double r = right.as_number();
            
            switch (expression.op) {
            case BinaryOperator::Add:
                return LuaValue::make_number(l + r);
            case BinaryOperator::Subtract:
                return LuaValue::make_number(l - r);
            case BinaryOperator::Multiply:
                return LuaValue::make_number(l * r);
            case BinaryOperator::Divide:
                return LuaValue::make_number(l / r);
            case BinaryOperator::FloorDivide:
                return LuaValue::make_number(std::floor(l / r));
            case BinaryOperator::Modulo:
                return LuaValue::make_number(std::fmod(l, r));
            case BinaryOperator::Power:
                return LuaValue::make_number(std::pow(l, r));
            default:
                break;
            }
        }

        // String concatenation
        if (expression.op == BinaryOperator::Concatenate) {
            std::string result;
            if (left.is_string()) {
                result += left.as_string();
            } else if (left.is_number()) {
                result += std::to_string(left.as_number());
            }
            if (right.is_string()) {
                result += right.as_string();
            } else if (right.is_number()) {
                result += std::to_string(right.as_number());
            }
            return LuaValue::make_string(result);
        }

        throw RuntimeError("unsupported operands for binary expression");
    }

    // Evaluate unary expression
    LuaValue evaluate_unary_expression(const UnaryExpressionNode& expression) {
        if (expression.operand == nullptr) {
            throw RuntimeError("unary expression is missing an operand");
        }

        const auto operand = evaluate_expression(*expression.operand);
        
        switch (expression.op) {
        case UnaryOperator::Negate:
            if (operand.is_number()) {
                return LuaValue::make_number(-operand.as_number());
            }
            throw RuntimeError("attempt to negate non-number");
        case UnaryOperator::LogicalNot:
            return LuaValue::make_boolean(!operand.truthy());
        case UnaryOperator::Length:
            if (operand.is_string()) {
                return LuaValue::make_number(static_cast<double>(operand.as_string().length()));
            }
            if (operand.is_table()) {
                return LuaValue::make_number(static_cast<double>(operand.as_table()->length()));
            }
            throw RuntimeError("attempt to get length of non-string/table");
        case UnaryOperator::BitwiseNot:
            // TODO: Implement bitwise not
            throw RuntimeError("bitwise not not yet implemented");
        }

        throw RuntimeError("unsupported operand for unary expression");
    }

    // Evaluate grouped expression
    LuaValue evaluate_group_expression(const GroupExpressionNode& expression) {
        if (expression.expression == nullptr) {
            throw RuntimeError("group expression is missing an inner expression");
        }
        return evaluate_expression(*expression.expression);
    }

    // Evaluate table constructor
    LuaValue evaluate_table_constructor(const TableConstructorNode& constructor) {
        auto table = std::make_shared<LuaTable>();
        size_t array_index = 1;

        for (const auto& field : constructor.fields) {
            if (field == nullptr) continue;

            const auto& table_field = static_cast<const TableFieldNode&>(*field);
            
            if (table_field.key != nullptr) {
                // Explicit key: {[key] = value} or {key = value}
                LuaValue key = evaluate_expression(*table_field.key);
                LuaValue value = table_field.value != nullptr 
                    ? evaluate_expression(*table_field.value)
                    : LuaValue::make_nil();
                table->set(key, value);
            } else if (table_field.value != nullptr) {
                // Array-style: {value}
                LuaValue value = evaluate_expression(*table_field.value);
                table->set(LuaValue::make_number(static_cast<double>(array_index++)), value);
            }
        }

        return LuaValue::make_table(table);
    }

    // Evaluate index expression: table[key]
    LuaValue evaluate_index_expression(const IndexExpressionNode& expression) {
        if (expression.object == nullptr || expression.index == nullptr) {
            throw RuntimeError("index expression missing object or index");
        }

        LuaValue object = evaluate_expression(*expression.object);
        if (!object.is_table()) {
            throw RuntimeError("attempt to index non-table");
        }

        LuaValue index = evaluate_expression(*expression.index);
        return object.as_table()->get(index);
    }

    // Evaluate member expression: table.member
    LuaValue evaluate_member_expression(const MemberExpressionNode& expression) {
        if (expression.object == nullptr || expression.member == nullptr) {
            throw RuntimeError("member expression missing object or member");
        }

        LuaValue object = evaluate_expression(*expression.object);
        if (!object.is_table()) {
            throw RuntimeError("attempt to index non-table");
        }

        const auto& member_name = static_cast<const IdentifierNode&>(*expression.member).name;
        return object.as_table()->get(LuaValue::make_string(member_name));
    }

    // Evaluate function call
    LuaValue evaluate_call_expression(const CallExpressionNode& expression) {
        if (expression.callee == nullptr) {
            throw RuntimeError("call expression missing callee");
        }

        LuaValue callee = evaluate_expression(*expression.callee);
        if (!callee.is_callable()) {
            throw RuntimeError("attempt to call non-function");
        }

        // Evaluate arguments
        std::vector<LuaValue> args;
        for (const auto& arg : expression.arguments) {
            if (arg != nullptr) {
                args.push_back(evaluate_expression(*arg));
            }
        }

        auto func = callee.as_function();
        
        if (func->is_native()) {
            // Call native function
            auto results = func->native()(args);
            return results.empty() ? LuaValue::make_nil() : results[0];
        } else {
            // Call Lua function
            const auto& lua_func = func->lua();
            
            // Create new environment for function
            auto prev_env = current_env_;
            current_env_ = std::make_shared<Environment>(lua_func.closure_env);

            // Bind parameters
            for (size_t i = 0; i < lua_func.parameters.size(); ++i) {
                LuaValue arg = i < args.size() ? args[i] : LuaValue::make_nil();
                current_env_->define(lua_func.parameters[i], arg);
            }

            // Handle varargs
            if (lua_func.is_vararg && args.size() > lua_func.parameters.size()) {
                varargs_.clear();
                for (size_t i = lua_func.parameters.size(); i < args.size(); ++i) {
                    varargs_.push_back(args[i]);
                }
            }

            // Execute function body
            execute_node(*lua_func.body);

            current_env_ = prev_env;
            
            // Return last value on stack or nil
            if (!stack_.empty()) {
                LuaValue result = stack_.back();
                stack_.pop_back();
                return result;
            }
            return LuaValue::make_nil();
        }
    }

    // Evaluate function expression (lambda)
    LuaValue evaluate_function_expression(const FunctionExpressionNode& expression) {
        if (expression.body == nullptr) {
            throw RuntimeError("function expression missing body");
        }

        std::vector<std::string> params;
        for (const auto& param : expression.parameters) {
            if (param != nullptr) {
                params.push_back(static_cast<const IdentifierNode&>(*param).name);
            }
        }

        auto func = LuaFunction::make_lua(
            std::move(params),
            expression.body.get(),
            current_env_,
            expression.is_vararg
        );

        return LuaValue::make_function(func);
    }

    // Helper: compare values for equality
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
        case LuaValue::Type::Table:
            return left.as_table() == right.as_table();  // Reference equality
        case LuaValue::Type::Function:
            return left.as_function() == right.as_function();  // Reference equality
        }

        return false;
    }

    // Helper: ordered comparison
    static bool compare_ordered(const LuaValue& left, const LuaValue& right, BinaryOperator op) {
        if (left.is_number() && right.is_number()) {
            double l = left.as_number();
            double r = right.as_number();
            switch (op) {
            case BinaryOperator::Less: return l < r;
            case BinaryOperator::LessEqual: return l <= r;
            case BinaryOperator::Greater: return l > r;
            case BinaryOperator::GreaterEqual: return l >= r;
            default: break;
            }
        }
        if (left.is_string() && right.is_string()) {
            const auto& l = left.as_string();
            const auto& r = right.as_string();
            switch (op) {
            case BinaryOperator::Less: return l < r;
            case BinaryOperator::LessEqual: return l <= r;
            case BinaryOperator::Greater: return l > r;
            case BinaryOperator::GreaterEqual: return l >= r;
            default: break;
            }
        }
        throw RuntimeError("ordered comparison requires matching number or string operands");
    }
};

} // namespace moonpie::runtime
