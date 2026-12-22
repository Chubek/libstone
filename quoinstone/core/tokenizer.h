#ifndef QUOTEX_CORE_TOKENIZER_H
#define QUOTEX_CORE_TOKENIZER_H

#include <string>
#include <string_view>
#include <cstdint>
#include <optional>
#include <memory>

namespace quotex {

enum class CatCode : uint8_t {
    Escape = 0,
    BeginGroup = 1,
    EndGroup = 2,
    MathShift = 3,
    AlignmentTab = 4,
    EndOfLine = 5,
    Parameter = 6,
    Superscript = 7,
    Subscript = 8,
    Ignored = 9,
    Space = 10,
    Letter = 11,
    Other = 12,
    Active = 13,
    Comment = 14,
    Invalid = 15,
};

struct Token {
    CatCode cat_code;
    uint32_t char_code;
    std::string command_name; // empty unless cat_code == Escape
};

class Tokenizer {
public:
    Tokenizer();
    ~Tokenizer();

    // Set input source
    void set_input(const std::string& source);

    // Get the next token
    Token next_token();

    // Peek at the next token without consuming
    Token peek_token();

    // Get current line number
    int line_number() const;

    // Get current column
    int column() const;

    // Set category code for a character
    void set_cat_code(uint32_t ch, CatCode code);

    // Get category code for a character
    CatCode cat_code(uint32_t ch) const;
    bool uses_default_cat_codes() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
