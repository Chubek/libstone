#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include <variant>
#include <stdexcept>
#include "tex_layout.hpp"

namespace quoinstone::document {
namespace format_io { class Writer; class Reader; }
enum class Cat : unsigned { escape, begin, end, math, align, newline, parameter,
    superscript, subscript, ignored, space, letter, other, active, comment, invalid, control };
struct Token {
    Cat cat;
    std::string text;
    std::size_t offset = 0;
    bool frozen = false;
    std::string file{};
    std::size_t end = 0;
    bool original = false;
    bool operator==(const Token& b) const { return cat == b.cat && text == b.text; }
};
using Tokens = std::vector<Token>;
struct SourceError : std::runtime_error {
    std::size_t offset;
    std::string file{};
    std::size_t end=0;
    bool original=false;
    std::vector<std::string> alternatives{};
    SourceError(const Token& token, const std::string& msg): std::runtime_error(msg), offset(token.offset),
        file(token.file),end(token.end),original(token.original) {}
    SourceError(std::size_t at, const std::string& msg): std::runtime_error(msg), offset(at) {}
};
struct TokenLimits { std::size_t source_bytes=8*1024*1024, steps=500000, output_tokens=200000, groups=128; };
class TokenMachine {
public:
    struct ScriptOutput { std::string text; bool literal = false; };
    using Script = std::function<ScriptOutput(std::size_t, TokenMachine&)>;
    using Input = std::function<std::pair<std::string, std::string>(std::string_view, std::string_view)>;
    explicit TokenMachine(std::string_view input, TokenLimits limits={});
    Tokens run(const Script& script = {}, const Input& input = {}, bool plain = false, bool dumping = false);
    using SourceIdentity = std::function<bool(std::string_view,std::string_view)>;
    void source_identity(std::string file,bool original, SourceIdentity check={},std::size_t max_depth=128) {
        input_file_=std::move(file); original_=original; check_original_=std::move(check); max_include_depth_=max_depth;
    }
    void dump(format_io::Writer&) const;
    void load(format_io::Reader&);
    long long get_count(unsigned index) const { return count(index); }
    void set_count(unsigned index, int value) { put_count(index, value); }
    std::string expand_script_tokens(std::string_view source);
    void define_script_macro(const std::string& name, unsigned arity, std::string_view source);
private:
    struct Macro { Tokens prefix, replacement; std::vector<Tokens> delimiters; bool protect=false; std::optional<Tokens> optional_first; bool operator==(const Macro&) const = default; };
    struct Primitive { std::string name; bool operator==(const Primitive&) const = default; };
    // monostate explicitly shadows a primitive or outer definition.
    enum class RegisterKind : unsigned { count, dimen, skip, toks };
    struct Register { RegisterKind kind; unsigned index; bool operator==(const Register&) const = default; };
    using Meaning = std::variant<std::monostate, Primitive, Macro, Token, Register>;
    struct Frame {
        std::map<std::string, Meaning> meanings;
        std::map<std::string, Cat> cats;
        std::map<unsigned, long long> counts;
        std::map<unsigned, texlayout::Sp> dimens;
        std::map<unsigned, texlayout::Glue> skips;
        std::map<unsigned, Tokens> boxes, toks;
    };
    std::string source_;
    std::size_t pos_=0, steps_=0;
    bool line_empty_=true, space_pending_=false, global_=false;
    std::deque<Token> pending_;
    struct InputFrame {
        std::string source, file;
        std::size_t pos;
        bool line_empty, space_pending;
        std::deque<Token> pending;
        bool original;
    };
    std::string input_file_;
    bool original_=false;
    SourceIdentity check_original_;
    std::size_t max_include_depth_=128;
    std::vector<InputFrame> inputs_;
    std::size_t input_bytes_ = 0;
    std::vector<Frame> frames_{1};
    std::vector<bool> brace_groups_;
    enum class Branch { then_branch, else_branch, case_branch };
    std::vector<Branch> conditions_;
    unsigned captured_depth_=0;
    Tokens execute(const Script&,const Input&,bool plain,bool dumping);
    TokenLimits limits_;
    std::optional<Token> raw();
    Token need(const char* purpose);
    Token nonspace(const char* purpose);
    void unread(Token);
    void prepend(const Tokens&);
    Cat category(std::string_view) const;
    static std::string key(const Token&);
    const Macro* macro(const Token&) const;
    Meaning meaning(const Token&) const;
    std::string_view primitive(const Token&) const;
    bool is_conditional(const Token&) const;
    bool condition(const Token&);
    bool conditional_token(const Token&, std::size_t floor);
    Token expanded_operand();
    std::string scan_csname(bool eager, std::size_t depth);
    std::string_view register_name(const Token&) const;
    unsigned register_index(const Token&);
    void assign(const std::string&, Meaning, bool);
    Tokens group(Token);
    Tokens argument();
    Tokens bracket_argument(Token);
    Tokens token_register(unsigned) const;
    Tokens delimited(const Tokens&);
    Tokens replacement(const Token&, Macro);
    Tokens expand_definition(Tokens);
    Tokens lex_script_tokens(std::string_view source);
    Tokens literal_tokens(std::string_view text);
    void open_input(const Input&);
    void validate_replacement(const Tokens&, std::size_t) const;
    Tokens one(Token, bool eager=false, std::size_t depth=0);
    void define(const Token&, bool, bool, bool);
    void newcommand(const Token&, bool, bool);
    void skip_branch(bool until_else, long long case_index=-1);
    bool is_control(const Token&, std::string_view) const;
    long long number(std::size_t depth=0);
    long long integer_expression(std::size_t depth, unsigned precedence = 1);
    long long scan_numexpr(std::size_t depth);
    unsigned register_index();
    long long count(unsigned) const;
    void put_count(unsigned,long long);
    texlayout::Sp dimen(unsigned) const;
    texlayout::Glue skip(unsigned) const;
    void put_dimen(unsigned,texlayout::Sp);
    void put_skip(unsigned,texlayout::Glue);
    Token numerical_token();
    bool keyword(std::string_view);
    texlayout::Sp scan_dimension(unsigned* order=nullptr);
    texlayout::Glue scan_glue();
    Tokens scan_drawing(Token command);
    static Tokens layout_tokens(std::string, const std::string&, std::size_t);
    void tick(std::size_t);
    void scope_begin(std::size_t, bool);
    void scope_end(std::size_t, bool);
};
}
