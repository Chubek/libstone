#ifndef SYNTHMX_MODEL_HPP
#define SYNTHMX_MODEL_HPP

#include <synthmx/runtime.hpp>

#include <functional>
#include <optional>
#include <set>
#include <span>
#include <variant>

namespace smx
{
enum class Type { bytes, count, names, flag };
enum class Effect { pure, stdin_read, directory_read, option_read, metadata, traversal };
using Value = std::variant<Bytes, Count, Names, bool>;

struct Span
{
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t length = 0;
};

struct Diagnostic : std::runtime_error
{
    const Span span;

    Diagnostic(Span location, const std::string& message)
        : std::runtime_error(message), span(location) {}
};

[[noreturn]] inline void error_at(Span span, std::string message)
{
    throw Diagnostic(span, message);
}

struct CppOperation
{
    enum class Form { call, input_member, input_call };
    std::string_view spelling;
    Form form = Form::call;
};

struct Operation
{
    std::string_view name;
    Type result;
    std::vector<Type> operands;
    std::function<Value(const Input&, std::span<const Value>)> evaluate;
    CppOperation cpp;
    Effect effect;
};

const Operation* operation(std::string_view name);

struct Rule
{
    std::string hole;
    Type type;
    const Operation* op = nullptr;
    std::vector<std::string> operands;
    std::optional<Value> literal;
    Span hole_span;
    Span type_span;
    Span rhs_span;
    std::vector<Span> operand_spans;
};

struct Scenario
{
    Input input;
    Result expected;
    std::string name;
    Span span;
    std::optional<Invocation> invocation;
};

struct Spec
{
    std::string name;
    Source source = Source::stdin_bytes;
    std::string root;
    std::size_t depth = 8;
    std::size_t steps = 20000;
    std::size_t candidates = 20000;
    std::size_t work = 200000;
    std::vector<Rule> rules;
    std::vector<Scenario> cases;
    Span root_span;
    bool structured = false;
    std::optional<Cli> cli;
    std::set<Effect> capabilities;
};

Spec parse(std::istream& source);
}
#endif
