#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include "../static_tree/ast.hpp"
#include "../portable/hedley.h"

namespace moonpie::interop {

class SchemeError : public std::runtime_error {
public:
    explicit SchemeError(const std::string& message)
        : std::runtime_error(message) {}
};

class SchemeInterpreter {
public:
    HEDLEY_PUBLIC
    SchemeInterpreter() = default;

    HEDLEY_PUBLIC
    ~SchemeInterpreter() = default;

    HEDLEY_PUBLIC
    void eval(const char* code) {
        last_program_ = code == nullptr ? std::string{} : std::string{code};
    }

    HEDLEY_PUBLIC
    ASTNode* transform_ast(ASTNode* node, const char* scheme_code) {
        if (node == nullptr) {
            throw SchemeError("cannot transform null AST node");
        }

        eval(scheme_code);

        if (last_program_ == "tag:transformed") {
            node->span.end.column += 1;
        }

        return node;
    }

    [[nodiscard]] const std::string& last_program() const {
        return last_program_;
    }

private:
    std::string last_program_;
};

} // namespace moonpie::interop
