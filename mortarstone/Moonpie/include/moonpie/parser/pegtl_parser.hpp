#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include "../static_tree/ast.hpp"

namespace moonpie::parser {

class ParseError : public std::runtime_error {
public:
    explicit ParseError(const std::string& message)
        : std::runtime_error(message) {}
};

std::unique_ptr<ProgramNode> parse(const std::string& source);

} // namespace moonpie::parser

#include "pegtl_parser_impl.hpp"
