#include "model.hpp"

#include <charconv>
#include <cstddef>

namespace smx
{
namespace
{
bool alpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool digit(char c) { return c >= '0' && c <= '9'; }

class Line
{
    std::string_view rest;
    std::size_t number;

    void skip()
    {
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '\t' ||
                                 rest.front() == '\r'))
            rest.remove_prefix(1);
    }

public:
    Line(std::string_view text, std::size_t line) : rest(text), number(line) {}

    [[noreturn]] void error(std::string message) const
    {
        throw std::runtime_error("line " + std::to_string(number) + ": " + message);
    }

    bool ended()
    {
        skip();
        return rest.empty() || rest.starts_with('#');
    }

    bool take(std::string_view text)
    {
        skip();
        if (!rest.starts_with(text))
            return false;
        rest.remove_prefix(text.size());
        return true;
    }

    void require(std::string_view text)
    {
        if (!take(text))
            error("expected " + std::string(text));
    }

    std::string word()
    {
        skip();
        if (rest.empty() || !alpha(rest.front()))
            error("expected identifier");
        std::size_t length = 1;
        while (length < rest.size() && (alpha(rest[length]) || digit(rest[length])))
            ++length;
        auto name = std::string(rest.substr(0, length));
        rest.remove_prefix(length);
        return name;
    }

    std::size_t number_at_most(std::size_t maximum)
    {
        skip();
        std::size_t value = 0;
        const auto result = std::from_chars(rest.data(), rest.data() + rest.size(), value);
        if (result.ec != std::errc{} || value > maximum)
            error("expected an unsigned integer at most " + std::to_string(maximum));
        rest.remove_prefix(static_cast<std::size_t>(result.ptr - rest.data()));
        return value;
    }

    Bytes bytes()
    {
        require("\"");
        Bytes value;
        while (!rest.empty())
        {
            auto c = rest.front();
            rest.remove_prefix(1);
            if (c == '"')
                return value;
            if (c == '\\')
            {
                if (rest.empty())
                    error("incomplete escape");
                c = rest.front();
                rest.remove_prefix(1);
                switch (c)
                {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case '0': c = '\0'; break;
                case '"': case '\\': break;
                default: error("unknown string escape");
                }
            }
            value.push_back(c);
        }
        error("unterminated string");
    }
};

Type parse_type(Line& line)
{
    const auto name = line.word();
    if (name == "Bytes") return Type::bytes;
    if (name == "Count") return Type::count;
    if (name == "Names") return Type::names;
    if (name == "Flag") return Type::flag;
    line.error("unknown type " + name);
}

Scenario parse_case(Line& line, Source source)
{
    Scenario row;
    if (source == Source::stdin_bytes)
        row.input.bytes = line.bytes();
    else
    {
        auto flag = line.word();
        if (flag != "true" && flag != "false")
            line.error("expected true or false for the all flag");
        row.input.all = flag == "true";
        row.input.names = {".", ".."};
        line.require("[");
        if (!line.take("]"))
        {
            do
            {
                auto name = line.bytes();
                if (name.empty() || name == "." || name == ".." ||
                    name.find('/') != Bytes::npos || name.find('\0') != Bytes::npos ||
                    std::find(row.input.names.begin(), row.input.names.end(), name) !=
                        row.input.names.end())
                    line.error("invalid or duplicate directory name");
                row.input.names.push_back(std::move(name));
            } while (line.take(","));
            line.require("]");
        }
    }
    line.require("=>");
    row.stdout_bytes = line.bytes();
    return row;
}
}

Spec parse(std::istream& source)
{
    Spec spec;
    std::string text;
    std::size_t number = 0;
    bool has_source = false;
    bool has_depth = false;
    bool has_budget = false;
    while (std::getline(source, text))
    {
        Line line(text, ++number);
        if (line.ended())
            continue;
        const auto command = line.word();
        if (command == "program" && spec.name.empty())
            spec.name = line.word();
        else if (command == "source" && !has_source)
        {
            const auto name = line.word();
            if (name == "directory")
                spec.source = Source::directory;
            else if (name != "stdin")
                line.error("expected stdin or directory");
            has_source = true;
        }
        else if (command == "synthesize" && spec.root.empty())
            spec.root = line.word();
        else if (command == "depth" && !has_depth)
        {
            spec.depth = line.number_at_most(32);
            has_depth = true;
        }
        else if (command == "budget" && !has_budget)
        {
            spec.steps = line.number_at_most(20000);
            spec.candidates = line.number_at_most(20000);
            spec.work = line.number_at_most(200000);
            has_budget = true;
        }
        else if (command == "rule")
        {
            auto hole = line.word();
            line.require(":");
            const auto type = parse_type(line);
            line.require("=");
            const auto name = line.word();
            const auto* op = operation(name);
            if (!op)
                line.error("unknown operation " + name);
            std::vector<std::string> operands;
            line.require("(");
            if (!line.take(")"))
            {
                do { operands.push_back(line.word()); } while (line.take(","));
                line.require(")");
            }
            spec.rules.push_back({std::move(hole), type, op, std::move(operands), number});
        }
        else if (command == "case" && has_source)
            spec.cases.push_back(parse_case(line, spec.source));
        else
            line.error("unexpected or repeated declaration " + command);
        if (!line.ended())
            line.error("unexpected trailing text");
    }
    if (source.bad())
        throw std::runtime_error("could not read specification");
    if (spec.name.empty() || !has_source || spec.root.empty() || spec.cases.empty())
        throw std::runtime_error("expected program, source, synthesize and at least one case");
    return spec;
}
}
