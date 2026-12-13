#ifndef SYNTHMX_MODEL_HPP
#define SYNTHMX_MODEL_HPP

#include <synthmx/runtime.hpp>

#include <functional>
#include <span>
#include <variant>

namespace smx
{
enum class Type { bytes, count, names, flag };
using Value = std::variant<Bytes, Count, Names, bool>;

struct Operation
{
    std::string_view name;
    Type result;
    std::vector<Type> operands;
    std::function<Value(const Input&, std::span<const Value>)> evaluate;
    std::string_view cpp;
};

const Operation* operation(std::string_view name);

struct Rule
{
    std::string hole;
    Type type;
    const Operation* op;
    std::vector<std::string> operands;
    std::size_t line;
};

struct Scenario
{
    Input input;
    Bytes stdout_bytes;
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
};

Spec parse(std::istream& source);
}
#endif
