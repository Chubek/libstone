#include <moonpie/parser/pegtl_parser.hpp>
#include <cassert>
#include <string>

int main() {
    {
        const std::string source = "local x = 42";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->type == moonpie::NodeType::Program);
        assert(ast->children.size() == 1);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        assert(local != nullptr);
        assert(local->name != nullptr);
        assert(local->name->name == "x");
        auto* number = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
        assert(number != nullptr);
        assert(number->value == 42.0);
    }

    {
        const std::string source = "local greeting = \"hello\"";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
        assert(string_literal != nullptr);
        assert(string_literal->value == "hello");
    }

    {
        const std::string source =
            "local escaped = \"line\\nindent\\z  \ntrim\\x21\\33\\u{41}\"";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
        assert(string_literal != nullptr);
        assert(string_literal->value == "line\nindenttrim!!A");
    }

    {
        const std::string source = "local escaped = \"smile: \\u{1F642}\"";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
        assert(string_literal != nullptr);
        assert(string_literal->value == "smile: \xF0\x9F\x99\x82");
    }

    {
        const std::string source = "local block = [=[hello\nworld]=]";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
        assert(string_literal != nullptr);
        assert(string_literal->value == "hello\nworld");
    }

    {
        const std::string source = "local block = [[\nhello\nworld]]";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(local->initializer);
        assert(string_literal != nullptr);
        assert(string_literal->value == "hello\nworld");
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local = 42");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        const std::string source = "local sum = 20 + 22";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Add);
        assert(binary->left != nullptr);
        assert(binary->right != nullptr);
    }

    {
        const std::string source = "local result = 2 + 3 * 4";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Add);
        auto* right = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->right);
        assert(right != nullptr);
        assert(right->op == moonpie::BinaryOperator::Multiply);
    }

    {
        const std::string source = "local result = 9 - 3 - 2";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Subtract);
        auto* left = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->left);
        assert(left != nullptr);
        assert(left->op == moonpie::BinaryOperator::Subtract);
    }

    {
        const std::string source = "local result = 2 ^ 3 ^ 4";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Power);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(binary->left) != nullptr);
        auto* right = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->right);
        assert(right != nullptr);
        assert(right->op == moonpie::BinaryOperator::Power);
    }

    {
        const std::string source = "local result = 'a' .. 'b' .. 'c'";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Concatenate);
        assert(dynamic_cast<moonpie::StringLiteralNode*>(binary->left) != nullptr);
        auto* right = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->right);
        assert(right != nullptr);
        assert(right->op == moonpie::BinaryOperator::Concatenate);
    }

    {
        const std::string source = "local result = -(2 + 3) * 4";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::Multiply);
        auto* unary = dynamic_cast<moonpie::UnaryExpressionNode*>(binary->left);
        assert(unary != nullptr);
        auto* group = dynamic_cast<moonpie::GroupExpressionNode*>(unary->operand);
        assert(group != nullptr);
        auto* inner = dynamic_cast<moonpie::BinaryExpressionNode*>(group->expression);
        assert(inner != nullptr);
        assert(inner->op == moonpie::BinaryOperator::Add);
    }

    {
        const std::string source = "local flag = not nil\nlocal truth = true\nlocal nothing = nil";
        auto ast = moonpie::parser::parse(source);
        assert(ast->children.size() == 3);
        auto* flag_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
        auto* unary = dynamic_cast<moonpie::UnaryExpressionNode*>(flag_local->initializer);
        assert(unary != nullptr);
        assert(unary->op == moonpie::UnaryOperator::LogicalNot);
        assert(dynamic_cast<moonpie::NilLiteralNode*>(unary->operand) != nullptr);
        auto* truth_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(truth_local->initializer) != nullptr);
        auto* nil_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[2].get());
        assert(dynamic_cast<moonpie::NilLiteralNode*>(nil_local->initializer) != nullptr);
    }

    {
        const std::string source = "local result = not false and 1 == 1 or nil ~= false";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* binary = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(binary != nullptr);
        assert(binary->op == moonpie::BinaryOperator::LogicalOr);
        auto* left = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->left);
        assert(left != nullptr);
        assert(left->op == moonpie::BinaryOperator::LogicalAnd);
        auto* equality = dynamic_cast<moonpie::BinaryExpressionNode*>(left->right);
        assert(equality != nullptr);
        assert(equality->op == moonpie::BinaryOperator::Equal);
        auto* inequality = dynamic_cast<moonpie::BinaryExpressionNode*>(binary->right);
        assert(inequality != nullptr);
        assert(inequality->op == moonpie::BinaryOperator::NotEqual);
    }

    {
        const std::string source = "local result = 2 < 3 and \"a\" <= \"b\" and 4 >= 4";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* root = dynamic_cast<moonpie::BinaryExpressionNode*>(local->initializer);
        assert(root != nullptr);
        assert(root->op == moonpie::BinaryOperator::LogicalAnd);
    }

    {
        const std::string source = "local value = print(1, 2 + 3)";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* call = dynamic_cast<moonpie::CallExpressionNode*>(local->initializer);
        assert(call != nullptr);
        auto* callee = dynamic_cast<moonpie::IdentifierNode*>(call->callee);
        assert(callee != nullptr);
        assert(callee->name == "print");
        assert(call->arguments.size() == 2);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(call->arguments[0]) != nullptr);
        auto* arg_binary = dynamic_cast<moonpie::BinaryExpressionNode*>(call->arguments[1]);
        assert(arg_binary != nullptr);
        assert(arg_binary->op == moonpie::BinaryOperator::Add);
    }

    {
        const std::string source = "print(1)\nlocal answer = foo()(2)";
        auto ast = moonpie::parser::parse(source);
        assert(ast->children.size() == 2);
        auto* expr_stmt = dynamic_cast<moonpie::ExpressionStatementNode*>(ast->children[0].get());
        assert(expr_stmt != nullptr);
        auto* stmt_call = dynamic_cast<moonpie::CallExpressionNode*>(expr_stmt->expression);
        assert(stmt_call != nullptr);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
        assert(local != nullptr);
        auto* outer_call = dynamic_cast<moonpie::CallExpressionNode*>(local->initializer);
        assert(outer_call != nullptr);
        auto* inner_call = dynamic_cast<moonpie::CallExpressionNode*>(outer_call->callee);
        assert(inner_call != nullptr);
    }

    {
        const std::string source = "local value = foo(bar(1), baz())";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* call = dynamic_cast<moonpie::CallExpressionNode*>(local->initializer);
        assert(call != nullptr);
        assert(call->arguments.size() == 2);
        assert(dynamic_cast<moonpie::CallExpressionNode*>(call->arguments[0]) != nullptr);
        assert(dynamic_cast<moonpie::CallExpressionNode*>(call->arguments[1]) != nullptr);
    }

    {
        const std::string source = "local value = obj:method(1, 2)\nlocal text = printer'hello'\nlocal tbl = factory{answer = 42}";
        auto ast = moonpie::parser::parse(source);
        assert(ast->children.size() == 3);

        auto* method_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
        auto* method_call = dynamic_cast<moonpie::CallExpressionNode*>(method_local->initializer);
        assert(method_call != nullptr);
        assert(method_call->uses_self_syntax);
        assert(method_call->method_name != nullptr);
        assert(method_call->method_name->name == "method");
        assert(method_call->arguments.size() == 2);

        auto* string_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
        auto* string_call = dynamic_cast<moonpie::CallExpressionNode*>(string_local->initializer);
        assert(string_call != nullptr);
        assert(string_call->arguments.size() == 1);
        assert(dynamic_cast<moonpie::StringLiteralNode*>(string_call->arguments[0]) != nullptr);

        auto* table_local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[2].get());
        auto* table_call = dynamic_cast<moonpie::CallExpressionNode*>(table_local->initializer);
        assert(table_call != nullptr);
        assert(table_call->arguments.size() == 1);
        assert(dynamic_cast<moonpie::TableConstructorNode*>(table_call->arguments[0]) != nullptr);
    }

    {
        const std::string source = "local long_text = printer[[hello\nworld]]";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* call = dynamic_cast<moonpie::CallExpressionNode*>(local->initializer);
        assert(call != nullptr);
        assert(call->arguments.size() == 1);
        auto* string_literal = dynamic_cast<moonpie::StringLiteralNode*>(call->arguments[0]);
        assert(string_literal != nullptr);
        assert(string_literal->value == "hello\nworld");
    }

    {
        const std::string source = "local value = ((factory())).items[1]";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* index = dynamic_cast<moonpie::IndexExpressionNode*>(local->initializer);
        assert(index != nullptr);
        auto* member = dynamic_cast<moonpie::MemberExpressionNode*>(index->table);
        assert(member != nullptr);
        auto* group = dynamic_cast<moonpie::GroupExpressionNode*>(member->table);
        assert(group != nullptr);
    }

    {
        const std::string source = "local t = {[foo()] = bar(), nested = {1; 2;}, 3;}";
        auto ast = moonpie::parser::parse(source);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        auto* table = dynamic_cast<moonpie::TableConstructorNode*>(local->initializer);
        assert(table != nullptr);
        assert(table->fields.size() == 3);
        assert(table->fields[0]->kind == moonpie::TableFieldNode::Kind::Indexed);
        assert(table->fields[1]->kind == moonpie::TableFieldNode::Kind::Named);
        assert(table->fields[2]->kind == moonpie::TableFieldNode::Kind::Value);
        assert(dynamic_cast<moonpie::CallExpressionNode*>(table->fields[0]->key) != nullptr);
        assert(dynamic_cast<moonpie::CallExpressionNode*>(table->fields[0]->value) != nullptr);
        assert(dynamic_cast<moonpie::TableConstructorNode*>(table->fields[1]->value) != nullptr);
    }

    {
        const std::string source = "print(1)\nlocal x = 2";
        auto ast = moonpie::parser::parse(source);
        assert(ast->span.begin.line == 1);
        assert(ast->span.end.line == 2);
        auto* expr_stmt = dynamic_cast<moonpie::ExpressionStatementNode*>(ast->children[0].get());
        assert(expr_stmt != nullptr);
        assert(expr_stmt->span.begin.line == 1);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[1].get());
        assert(local != nullptr);
        assert(local->span.begin.line == 2);
    }


    {
        const std::string source = R"(-- comment
local value = 0x10
print('ok')
)";
        auto ast = moonpie::parser::parse(source);
        assert(ast->children.size() == 2);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
        assert(local != nullptr);
        auto* number = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
        assert(number != nullptr);
        assert(number->value == 16.0);
    }

    {
        const std::string source = R"(--[==[
comment body
]==]
local value = 7
)";
        auto ast = moonpie::parser::parse(source);
        assert(ast->children.size() == 1);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        assert(local != nullptr);
        auto* number = dynamic_cast<moonpie::NumberLiteralNode*>(local->initializer);
        assert(number != nullptr);
        assert(number->value == 7.0);
    }

    {
        const std::string source = "while true do end\nrepeat until false";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 2);
        auto* while_stmt = dynamic_cast<moonpie::WhileStatementNode*>(ast->children[0].get());
        assert(while_stmt != nullptr);
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(while_stmt->condition) != nullptr);
        assert(while_stmt->body != nullptr);
        auto* repeat_stmt = dynamic_cast<moonpie::RepeatStatementNode*>(ast->children[1].get());
        assert(repeat_stmt != nullptr);
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(repeat_stmt->condition) != nullptr);
        assert(repeat_stmt->body != nullptr);
    }

    {
        const std::string source = "if true then print(1) end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* if_stmt = dynamic_cast<moonpie::IfStatementNode*>(ast->children[0].get());
        assert(if_stmt != nullptr);
        assert(if_stmt->clauses.size() == 1);
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(if_stmt->clauses[0].condition) != nullptr);
        assert(if_stmt->clauses[0].body != nullptr);
        assert(if_stmt->else_body == nullptr);
    }

    {
        const std::string source = "if true then print(1) elseif false then print(2) else print(3) end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* if_stmt = dynamic_cast<moonpie::IfStatementNode*>(ast->children[0].get());
        assert(if_stmt != nullptr);
        assert(if_stmt->clauses.size() == 2);
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(if_stmt->clauses[0].condition) != nullptr);
        assert(dynamic_cast<moonpie::BooleanLiteralNode*>(if_stmt->clauses[1].condition) != nullptr);
        assert(if_stmt->clauses[0].body != nullptr);
        assert(if_stmt->clauses[1].body != nullptr);
        assert(if_stmt->else_body != nullptr);
    }

    {
        const std::string source = "a.b, c[d] = 1, 2";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* assign_stmt = dynamic_cast<moonpie::AssignmentStatementNode*>(ast->children[0].get());
        assert(assign_stmt != nullptr);
        assert(assign_stmt->variables.size() == 2);
        assert(assign_stmt->values.size() == 2);
    }

    {
        const std::string source = "break\na, b = 3, foo()\nreturn 1, 2";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 3);
        auto* break_stmt = dynamic_cast<moonpie::BreakStatementNode*>(ast->children[0].get());
        assert(break_stmt != nullptr);
        auto* assign_stmt = dynamic_cast<moonpie::AssignmentStatementNode*>(ast->children[1].get());
        assert(assign_stmt != nullptr);
        assert(assign_stmt->variables.size() == 2);
        assert(assign_stmt->values.size() == 2);
        auto* lhs0 = dynamic_cast<moonpie::IdentifierNode*>(assign_stmt->variables[0]);
        auto* lhs1 = dynamic_cast<moonpie::IdentifierNode*>(assign_stmt->variables[1]);
        assert(lhs0 != nullptr);
        assert(lhs1 != nullptr);
        assert(lhs0->name == "a");
        assert(lhs1->name == "b");
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(assign_stmt->values[0]) != nullptr);
        assert(dynamic_cast<moonpie::CallExpressionNode*>(assign_stmt->values[1]) != nullptr);
        auto* return_stmt = dynamic_cast<moonpie::ReturnStatementNode*>(ast->children[2].get());
        assert(return_stmt != nullptr);
        assert(return_stmt->values.size() == 2);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(return_stmt->values[0]) != nullptr);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(return_stmt->values[1]) != nullptr);
    }

    {
        const std::string source = "for i = 1, 10, 2 do end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* for_stmt = dynamic_cast<moonpie::NumericForStatementNode*>(ast->children[0].get());
        assert(for_stmt != nullptr);
        assert(for_stmt->variable != nullptr);
        assert(for_stmt->variable->name == "i");
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(for_stmt->initial) != nullptr);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(for_stmt->limit) != nullptr);
        assert(dynamic_cast<moonpie::NumberLiteralNode*>(for_stmt->step) != nullptr);
        assert(for_stmt->body != nullptr);
    }

    {
        const std::string source = "::label::\ngoto label\nfunction foo.bar:baz(a, b, ...) end\nlocal function helper(x) end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 4);
        auto* label = dynamic_cast<moonpie::LabelStatementNode*>(ast->children[0].get());
        assert(label != nullptr);
        assert(label->name != nullptr);
        assert(label->name->name == "label");
        auto* go_to = dynamic_cast<moonpie::GotoStatementNode*>(ast->children[1].get());
        assert(go_to != nullptr);
        assert(go_to->target != nullptr);
        assert(go_to->target->name == "label");
        auto* function_decl = dynamic_cast<moonpie::FunctionDeclarationNode*>(ast->children[2].get());
        assert(function_decl != nullptr);
        assert(function_decl->name != nullptr);
        assert(function_decl->name->name == "baz");
        assert(function_decl->body != nullptr);
        auto* local_function = dynamic_cast<moonpie::LocalFunctionDeclarationNode*>(ast->children[3].get());
        assert(local_function != nullptr);
        assert(local_function->name != nullptr);
        assert(local_function->name->name == "helper");
        assert(local_function->body != nullptr);
    }

    {
        const std::string source = "for key, value in pairs(t), next, state do print(key, value) end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* for_stmt = dynamic_cast<moonpie::GenericForStatementNode*>(ast->children[0].get());
        assert(for_stmt != nullptr);
        assert(for_stmt->variables.size() == 2);
        assert(for_stmt->variables[0]->name == "key");
        assert(for_stmt->variables[1]->name == "value");
        assert(for_stmt->iterators.size() == 3);
        assert(for_stmt->body != nullptr);
    }

    {
        const std::string source = "local a, b = 1, function(x, ...) return x end";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        assert(ast->children.size() == 1);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children[0].get());
        assert(local != nullptr);
        assert(local->names.size() == 2);
        assert(local->initializers.size() == 2);
        assert(local->names[0]->name == "a");
        assert(local->names[1]->name == "b");
        auto* function_expr = dynamic_cast<moonpie::FunctionExpressionNode*>(local->initializers[1]);
        assert(function_expr != nullptr);
        assert(function_expr->parameters.size() == 1);
        assert(function_expr->parameters[0]->name == "x");
        assert(function_expr->has_varargs);
    }

    {
        const std::string source = "local t = {answer = 42, [key] = value, 'tail'}";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        auto* local = dynamic_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        assert(local != nullptr);
        auto* table = dynamic_cast<moonpie::TableConstructorNode*>(local->initializer);
        assert(table != nullptr);
        assert(table->fields.size() == 3);
        assert(table->fields[0]->kind == moonpie::TableFieldNode::Kind::Named);
        assert(table->fields[1]->kind == moonpie::TableFieldNode::Kind::Indexed);
        assert(table->fields[2]->kind == moonpie::TableFieldNode::Kind::Value);
    }

    {
        const std::string source = "obj.field[index] = foo ^ 2 // 3 .. 'x'";
        auto ast = moonpie::parser::parse(source);
        assert(ast != nullptr);
        auto* assign = dynamic_cast<moonpie::AssignmentStatementNode*>(ast->children.front().get());
        assert(assign != nullptr);
        assert(assign->variables.size() == 1);
        assert(dynamic_cast<moonpie::IndexExpressionNode*>(assign->variables[0]) != nullptr);
        auto* concat = dynamic_cast<moonpie::BinaryExpressionNode*>(assign->values[0]);
        assert(concat != nullptr);
        assert(concat->op == moonpie::BinaryOperator::Concatenate);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local foo = 1 +");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local broken = [[unterminated");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local broken = [=[unterminated]]");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local t = {[key] value}");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local value = obj:(1)");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local value = foo(,)");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local escaped = \"\\q\"");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local escaped = \"\\x4\"");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("local escaped = \"\\u{}\"");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("if true print(1) end");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("for i = 1, 10 end");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        bool threw = false;
        try {
            (void)moonpie::parser::parse("goto ::label::");
        } catch (const moonpie::parser::ParseError&) {
            threw = true;
        }
        assert(threw);
    }

    return 0;
}
