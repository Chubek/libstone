#ifndef QUOTEX_CORE_PARSER_H
#define QUOTEX_CORE_PARSER_H

#include <string>
#include <vector>
#include <memory>
#include <string_view>

namespace quotex {

class Tokenizer;
class Expander;

// AST node types
enum class NodeKind {
    Command,
    Group,
    Character,
    MathShift,
    AlignmentTab,
    Parameter,
    Superscript,
    Subscript,
    ActiveChar,
    Comment,
    Space,
    Macro,
    Register,
    Conditional,
    Assignment,
};

struct AstNode {
    NodeKind kind;
    std::string text;
    std::vector<std::unique_ptr<AstNode>> children;
};

class Parser {
public:
    Parser(Tokenizer& tokenizer, Expander& expander);

    // Parse the full input into an AST
    std::unique_ptr<AstNode> parse();

    // Parse a single token
    std::unique_ptr<AstNode> parse_token();

    // Parse a balanced group
    std::unique_ptr<AstNode> parse_group();

private:
    Tokenizer& tokenizer_;
    Expander& expander_;
};

} // namespace quotex

#endif
