#include "model.hpp"

#include <charconv>
#include <limits>
#include <unordered_set>
#include <utility>

namespace smx
{
namespace
{
bool alpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

enum class Kind { word, number, string, symbol, newline, end };

struct Token
{
    Kind kind;
    std::string text;
    Span span;
};

class Lexer
{
    std::string_view text;
    Span position;

    char pop()
    {
        const char c = text.front();
        text.remove_prefix(1);
        ++position.column;
        return c;
    }

    Token quoted()
    {
        const Span start = position;
        pop();
        Bytes value;
        while (!text.empty() && text.front() != '\n')
        {
            const Span escape = position;
            char c = pop();
            if (c == '"')
                return {Kind::string, std::move(value),
                        {start.line, start.column, position.column - start.column}};
            if (c == '\\')
            {
                if (text.empty() || text.front() == '\n')
                    error_at({escape.line, escape.column, 1}, "incomplete escape");
                c = pop();
                switch (c)
                {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case '0': c = '\0'; break;
                case '"': case '\\': break;
                default: error_at({escape.line, escape.column, 2}, "unknown string escape");
                }
            }
            value.push_back(c);
        }
        error_at({start.line, start.column, position.column - start.column},
                 "unterminated string");
    }

public:
    explicit Lexer(std::string_view input) : text(input) {}

    Token next()
    {
        while (!text.empty())
        {
            const char c = text.front();
            if (c == ' ' || c == '\t' || c == '\r')
                pop();
            else if (c == '#')
            {
                while (!text.empty() && text.front() != '\n')
                    pop();
            }
            else
                break;
        }
        if (text.empty())
            return {Kind::end, {}, position};

        const char c = text.front();
        if (c == '\n')
        {
            const Span start{position.line, position.column, 1};
            pop();
            ++position.line;
            position.column = 1;
            return {Kind::newline, {}, start};
        }
        if (c == '"')
            return quoted();

        const auto start = text;
        const auto column = position.column;
        Kind kind;
        if (alpha(c))
        {
            kind = Kind::word;
            do { pop(); } while (!text.empty() && (alpha(text.front()) || digit(text.front())));
        }
        else if (digit(c))
        {
            kind = Kind::number;
            do { pop(); } while (!text.empty() && digit(text.front()));
        }
        else if (std::string_view("{}:;=|(),[]").find(c) != std::string_view::npos)
        {
            kind = Kind::symbol;
            pop();
            if (c == '=' && !text.empty() && text.front() == '>')
                pop();
        }
        else
            error_at({position.line, column, 1}, "unexpected character");

        const auto length = position.column - column;
        return {kind, std::string(start.substr(0, length)), {position.line, column, length}};
    }
};

struct Fixture
{
    Scenario row;
    Span end;
    std::optional<Span> input;
    std::optional<Span> all;
    std::optional<Span> names;
    std::optional<Span> output;
};

class Parser
{
    Lexer lexer;
    std::optional<Token> current;
    Spec spec;
    bool has_source = false;
    bool has_depth = false;
    bool has_budget = false;
    bool has_grammar = false;
    std::unordered_set<std::string> fixture_names;
    std::vector<Fixture> fixtures;

    const Token& peek()
    {
        if (!current)
            current = lexer.next();
        while (spec.structured && current->kind == Kind::newline)
            current = lexer.next();
        return *current;
    }

    Token pop()
    {
        peek();
        auto token = std::move(*current);
        current.reset();
        return token;
    }

    Token require(Kind kind, std::string_view description, std::string_view context = {})
    {
        if (peek().kind != kind)
            error_at(peek().span, "expected " + std::string(description) + std::string(context));
        return pop();
    }

    bool at(std::string_view symbol)
    {
        return peek().kind == Kind::symbol && peek().text == symbol;
    }

    bool take(std::string_view symbol)
    {
        if (!at(symbol))
            return false;
        pop();
        return true;
    }

    void require(std::string_view symbol, std::string_view context = {})
    {
        if (!take(symbol))
            error_at(peek().span, "expected '" + std::string(symbol) + "'" + std::string(context));
    }

    Token word() { return require(Kind::word, "identifier"); }
    Token bytes(std::string_view context = {}) { return require(Kind::string, "string", context); }

    template <class Integer>
    Integer number_at_most(Integer maximum)
    {
        auto token = require(Kind::number, "unsigned integer");
        Integer value = 0;
        const auto result = std::from_chars(token.text.data(),
                                            token.text.data() + token.text.size(), value);
        if (result.ec != std::errc{} || value > maximum)
            error_at(token.span, "expected an unsigned integer at most " +
                                     std::to_string(maximum));
        return value;
    }

    bool flag(std::string_view context = {})
    {
        const auto& token = peek();
        if (token.kind != Kind::word || (token.text != "true" && token.text != "false"))
            error_at(token.span, "expected true or false for the all flag" + std::string(context));
        return pop().text == "true";
    }

    Names names(bool directory, std::string_view context = {})
    {
        Names value;
        if (directory)
            value = {".", ".."};
        require("[", context);
        if (!take("]"))
        {
            do
            {
                auto name = bytes(context);
                if (directory &&
                    (name.text.empty() || name.text.find('/') != Bytes::npos ||
                     name.text.find('\0') != Bytes::npos ||
                     std::find(value.begin(), value.end(), name.text) != value.end()))
                    error_at(name.span, "invalid or duplicate directory name" + std::string(context));
                value.push_back(std::move(name.text));
            } while (take(","));
            require("]", context);
        }
        return value;
    }

    Type parse_type(const Token& name)
    {
        if (name.text == "Bytes") return Type::bytes;
        if (name.text == "Count") return Type::count;
        if (name.text == "Names") return Type::names;
        if (name.text == "Flag") return Type::flag;
        error_at(name.span, "unknown type " + name.text);
    }

    void parse_call(Rule& rule, const Token& name)
    {
        rule.op = operation(name.text);
        if (!rule.op)
            error_at(name.span, "unknown operation " + name.text);
        require("(");
        if (!take(")"))
        {
            do
            {
                auto operand = word();
                rule.operands.push_back(std::move(operand.text));
                rule.operand_spans.push_back(operand.span);
            } while (take(","));
            require(")");
        }
    }

    void parse_alternative(Rule& rule)
    {
        const auto& token = peek();
        if (token.kind == Kind::string)
            rule.literal = bytes().text;
        else if (token.kind == Kind::number)
            rule.literal = number_at_most(std::numeric_limits<Count>::max());
        else if (token.kind == Kind::symbol && token.text == "[")
            rule.literal = names(false);
        else if (token.kind == Kind::word)
        {
            auto name = pop();
            if ((name.text == "true" || name.text == "false") && !at("("))
                rule.literal = name.text == "true";
            else
                parse_call(rule, name);
        }
        else
            error_at(token.span, "expected an operation call or literal");
    }

    void parse_rule()
    {
        const auto hole = word();
        require(":");
        const auto type_name = word();
        const auto type = parse_type(type_name);
        require("=");
        do
        {
            Rule rule;
            rule.hole = hole.text;
            rule.type = type;
            rule.hole_span = hole.span;
            rule.type_span = type_name.span;
            rule.rhs_span = peek().span;
            if (spec.structured)
                parse_alternative(rule);
            else
                parse_call(rule, word());
            spec.rules.push_back(std::move(rule));
        } while (spec.structured && take("|"));
    }

    void parse_case(const Token& command)
    {
        if (!has_source)
            error_at(command.span, "source must precede case declarations");
        Scenario row;
        row.span = command.span;
        if (spec.source == Source::stdin_bytes)
            row.input.bytes = bytes().text;
        else
        {
            row.input.all = flag();
            row.input.names = names(true);
        }
        require("=>");
        row.stdout_bytes = bytes().text;
        spec.cases.push_back(std::move(row));
    }

    void parse_fixture()
    {
        auto name = word();
        if (!fixture_names.insert(name.text).second)
            error_at(name.span, "duplicate fixture name " + name.text);
        Fixture fixture;
        fixture.row.name = std::move(name.text);
        fixture.row.span = name.span;
        const auto context = " (fixture " + fixture.row.name + ")";
        require("{", context);
        while (!at("}"))
        {
            if (peek().kind == Kind::end)
                error_at(peek().span, "expected '}' to close fixture " + fixture.row.name);
            const auto field = require(Kind::word, "fixture field name", context);
            if (field.text == "input")
            {
                begin_field(fixture.input, field, context);
                fixture.row.input.bytes = bytes(context).text;
            }
            else if (field.text == "stdout")
            {
                begin_field(fixture.output, field, context);
                fixture.row.stdout_bytes = bytes(context).text;
            }
            else if (field.text == "all")
            {
                begin_field(fixture.all, field, context);
                fixture.row.input.all = flag(context);
            }
            else if (field.text == "names")
            {
                begin_field(fixture.names, field, context);
                fixture.row.input.names = names(true, context);
            }
            else
                error_at(field.span, "unknown fixture field " + field.text + context);
            require(";", context);
        }
        fixture.end = pop().span;
        fixtures.push_back(std::move(fixture));
    }

    void begin_field(std::optional<Span>& location, const Token& field, const std::string& context)
    {
        if (location)
            error_at(field.span, "duplicate fixture field " + field.text + context);
        location = field.span;
        require(":", context);
    }

    void finish_fixtures()
    {
        for (auto& fixture : fixtures)
        {
            const auto context = " (fixture " + fixture.row.name + ")";
            if (spec.source == Source::stdin_bytes)
            {
                if (fixture.all)
                    error_at(*fixture.all, "all field requires a directory source" + context);
                if (fixture.names)
                    error_at(*fixture.names, "names field requires a directory source" + context);
                if (!fixture.input)
                    error_at(fixture.end, "missing fixture field input" + context);
            }
            else
            {
                if (fixture.input)
                    error_at(*fixture.input, "input field requires a stdin source" + context);
                if (!fixture.all)
                    error_at(fixture.end, "missing fixture field all" + context);
                if (!fixture.names)
                    error_at(fixture.end, "missing fixture field names" + context);
            }
            if (!fixture.output)
                error_at(fixture.end, "missing fixture field stdout" + context);
            spec.cases.push_back(std::move(fixture.row));
        }
    }

    void reject_duplicate(bool seen, const Token& command)
    {
        if (seen)
            error_at(command.span, "duplicate " + command.text + " declaration");
    }

    bool parse_setting(const Token& command)
    {
        if (command.text == "source")
        {
            reject_duplicate(has_source, command);
            const auto name = word();
            if (name.text == "directory")
                spec.source = Source::directory;
            else if (name.text != "stdin")
                error_at(name.span, "expected stdin or directory");
            has_source = true;
        }
        else if (command.text == "synthesize")
        {
            reject_duplicate(!spec.root.empty(), command);
            auto root = word();
            spec.root = std::move(root.text);
            spec.root_span = root.span;
        }
        else if (command.text == "depth")
        {
            reject_duplicate(has_depth, command);
            spec.depth = number_at_most<std::size_t>(32);
            has_depth = true;
        }
        else if (command.text == "budget")
        {
            reject_duplicate(has_budget, command);
            spec.steps = number_at_most<std::size_t>(20000);
            spec.candidates = number_at_most<std::size_t>(20000);
            spec.work = number_at_most<std::size_t>(200000);
            has_budget = true;
        }
        else
            return false;
        return true;
    }

    void legacy()
    {
        while (peek().kind != Kind::end)
        {
            if (peek().kind == Kind::newline)
            {
                pop();
                continue;
            }
            const auto command = word();
            if (command.text == "program")
            {
                reject_duplicate(!spec.name.empty(), command);
                spec.name = word().text;
            }
            else if (command.text == "rule")
                parse_rule();
            else if (command.text == "case")
                parse_case(command);
            else if (!parse_setting(command))
                error_at(command.span, "unexpected declaration " + command.text);

            if (peek().kind != Kind::newline && peek().kind != Kind::end)
                error_at(peek().span, "unexpected trailing text");
        }
    }

    void structured()
    {
        if (peek().kind == Kind::word && peek().text == "version")
            reject_duplicate(true, peek());
        if (peek().kind == Kind::end)
            error_at(peek().span, "missing program declaration");
        const auto program = word();
        if (program.text != "program")
            error_at(program.span, "expected program declaration");
        spec.name = word().text;
        require("{");
        while (!take("}"))
        {
            if (peek().kind == Kind::end)
                error_at(peek().span, "expected '}' to close program");
            const auto command = word();
            if (command.text == "grammar")
            {
                reject_duplicate(has_grammar, command);
                has_grammar = true;
                require("{");
                while (!take("}"))
                {
                    if (peek().kind == Kind::end)
                        error_at(peek().span, "expected '}' to close grammar");
                    parse_rule();
                    require(";");
                }
            }
            else if (command.text == "fixture")
                parse_fixture();
            else if (parse_setting(command))
                require(";");
            else
            {
                if (command.text == "program" || command.text == "version")
                    reject_duplicate(true, command);
                error_at(command.span, "unexpected declaration " + command.text);
            }
        }

        if (peek().kind == Kind::word && (peek().text == "program" || peek().text == "version"))
            reject_duplicate(true, peek());
        if (peek().kind != Kind::end)
            error_at(peek().span, "unexpected trailing text");
        if (!has_source)
            error_at(peek().span, "missing source declaration");
        if (!has_grammar)
            error_at(peek().span, "missing grammar declaration");
        finish_fixtures();
    }

public:
    explicit Parser(std::string_view input) : lexer(input) {}

    Spec parse()
    {
        while (peek().kind == Kind::newline)
            pop();
        if (peek().kind == Kind::word && peek().text == "version")
        {
            pop();
            const auto version = require(Kind::number, "version number");
            if (version.text != "2")
                error_at(version.span, "unsupported version " + version.text);
            if (!take(";"))
                require(Kind::newline, "newline or ';' after version");
            spec.structured = true;
            structured();
        }
        else
            legacy();

        if (spec.name.empty())
            error_at(peek().span, "missing program declaration");
        if (!has_source)
            error_at(peek().span, "missing source declaration");
        if (spec.root.empty())
            error_at(peek().span, "missing synthesize declaration");
        if (spec.cases.empty())
            error_at(peek().span, spec.structured ? "expected at least one fixture"
                                                 : "expected at least one case");
        return std::move(spec);
    }
};
}

Spec parse(std::istream& source)
{
    std::string input;
    std::string line;
    while (std::getline(source, line))
    {
        input += line;
        if (!source.eof())
            input += '\n';
    }
    if (source.bad())
        throw std::runtime_error("could not read specification");
    return Parser(input).parse();
}
}
