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
#include <stdexcept>

namespace quoinstone::document {
namespace format_io { class Writer; class Reader; }
enum class Cat : unsigned { escape, begin, end, math, align, newline, parameter,
    superscript, subscript, ignored, space, letter, other, active, comment, invalid, control };
struct Token {
    Cat cat;
    std::string text;
    std::size_t offset = 0;
    bool frozen = false;
    bool operator==(const Token& b) const { return cat == b.cat && text == b.text; }
};
using Tokens = std::vector<Token>;
struct SourceError : std::runtime_error {
    std::size_t offset;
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
    void dump(format_io::Writer&) const;
    void load(format_io::Reader&);
    long long get_count(unsigned index) const { return count(index); }
    void set_count(unsigned index, int value) { put_count(index, value); }
    std::string expand_script_tokens(std::string_view source);
    void define_script_macro(const std::string& name, unsigned arity, std::string_view source);
private:
    struct Macro { Tokens prefix, replacement; std::vector<Tokens> delimiters; bool protect=false; };
    struct Frame {
        std::map<std::string, Macro> macros;
        std::map<std::string, Cat> cats;
        std::map<unsigned, long long> counts;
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
    };
    std::string input_file_;
    std::vector<InputFrame> inputs_;
    std::size_t input_bytes_ = 0;
    std::vector<Frame> frames_{1};
    std::vector<bool> brace_groups_;
    std::vector<bool> conditions_;
    TokenLimits limits_;
    std::optional<Token> raw();
    Token need(const char* purpose);
    Token nonspace(const char* purpose);
    void unread(Token);
    void prepend(const Tokens&);
    Cat category(std::string_view) const;
    static std::string key(const Token&);
    const Macro* macro(const Token&) const;
    void assign(const std::string&, Macro, bool);
    Tokens group(Token);
    Tokens argument();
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
    void skip_branch(bool);
    bool is_control(const Token&, std::string_view) const;
    long long number(std::size_t depth=0);
    long long integer_expression(std::size_t depth, unsigned precedence = 1);
    long long scan_numexpr(std::size_t depth);
    unsigned register_index();
    long long count(unsigned) const;
    void put_count(unsigned,long long);
    void tick(std::size_t);
    void scope_begin(std::size_t, bool);
    void scope_end(std::size_t, bool);
};
}
