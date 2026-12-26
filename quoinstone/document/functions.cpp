#include "functions.hpp"
#include "format_io.hpp"
#include "records.hpp"
#include "string_literal.hpp"
#include "utf8.hpp"

#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <vector>

namespace quoinstone::document {
namespace {
constexpr std::size_t max_bytes = 8 * 1024 * 1024;
constexpr std::size_t max_nodes = 100000;
constexpr std::size_t max_depth = 128;

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool name_valid(std::string_view s) {
    if (s.empty() || s.size() > 128 || !letter(s.front())) return false;
    for (char c : s) if (!letter(c) && !(c >= '0' && c <= '9') && c != '_' && c != '-') return false;
    return true;
}

enum class Op { text, string, variable, lambda, apply, let, concat, string_concat, length, size, add, multiply, ifzero,
    record, get, own, set, prototype, clear_prototype, receive, send, variant, match };
struct Node {
    Op op;
    std::string text;
    std::shared_ptr<const std::string> source_owner;
    std::string_view lambda_source;
    std::vector<std::string> names;
    std::vector<std::vector<std::string>> patterns;
    std::vector<std::shared_ptr<const Node>> children;
};
using Expr = std::shared_ptr<const Node>;

class Parser {
public:
    explicit Parser(std::string_view source) : source_(source) {
        if (source.size() > max_bytes) throw std::length_error("function expression exceeds limit");
    }

    Expr parse() {
        owner_ = std::make_shared<const std::string>(source_);
        source_ = *owner_;
        auto value = expression(0);
        whitespace();
        if (pos_ != source_.size()) fail("unexpected text after expression");
        return value;
    }

private:
    [[noreturn]] void fail(const char* message) const {
        throw std::runtime_error("function expression at byte " + std::to_string(pos_) + ": " + message);
    }
    void whitespace() { while (pos_ < source_.size() && space(source_[pos_])) ++pos_; }
    std::string_view group(bool literals = true) {
        whitespace();
        if (pos_ == source_.size() || source_[pos_] != '{') fail("expected braced argument");
        const auto start = pos_;
        pos_ = expression_group_end(source_, start, literals);
        return source_.substr(start + 1, pos_ - start - 2);
    }
    Expr nested(std::size_t depth) {
        return nested_source(group(), depth);
    }
    Expr nested_source(std::string_view body, std::size_t depth) {
        Parser parser(body);
        parser.owner_ = owner_;
        parser.remaining_ = remaining_;
        auto value = parser.expression(depth);
        parser.whitespace();
        if (parser.pos_ != body.size()) parser.fail("unexpected text after expression");
        remaining_ = parser.remaining_;
        return value;
    }
    Expr expression(std::size_t depth) {
        if (depth >= max_depth) fail("expression nesting limit");
        if (!remaining_) fail("expression node limit");
        --remaining_;
        whitespace();
        const auto expression_start = pos_;
        auto node = std::make_shared<Node>();
        if (pos_ < source_.size() && source_[pos_] == '(') {
            node->op = Op::string;
            const auto end = string_literal_end(source_, pos_);
            while (++pos_ < end - 1) {
                if (source_[pos_] == '\\' &&
                    (source_[pos_ + 1] == ')' || source_[pos_ + 1] == '(' || source_[pos_ + 1] == '\\')) ++pos_;
                node->text += source_[pos_];
            }
            pos_ = end;
            return node;
        }
        if (pos_ == source_.size() || source_[pos_++] != '\\') fail("expected function expression");
        const auto start = pos_;
        while (pos_ < source_.size() && letter(source_[pos_])) ++pos_;
        const auto command = source_.substr(start, pos_ - start);
        if (command == "qtext") {
            node->op = Op::text;
            node->text = group(false);
        } else if (command == "qvar") {
            node->op = Op::variable;
            node->text = group();
            if (!name_valid(node->text)) fail("invalid variable name");
        } else if (command == "qfn" || command == "qlet") {
            node->op = command == "qfn" ? Op::lambda : Op::let;
            node->text = group();
            if (!name_valid(node->text)) fail("invalid variable name");
            node->children.push_back(nested(depth + 1));
            if (node->op == Op::let) node->children.push_back(nested(depth + 1));
            else {
                node->source_owner = owner_;
                node->lambda_source = source_.substr(expression_start, pos_ - expression_start);
            }
        } else if (command == "qrecord" || command == "qvariant") {
            node->op = command == "qrecord" ? Op::record : Op::variant;
            if (node->op == Op::variant) {
                node->text = group();
                if (!name_valid(node->text)) fail("invalid variant tag");
            }
            auto list = group();
            Parser parser(list);
            std::set<std::string> names;
            while (true) {
                parser.whitespace();
                if (parser.pos_ == list.size()) break;
                if (node->children.size() == 256) fail("record or variant item limit");
                if (node->op == Op::record) {
                    auto name = std::string(parser.group());
                    if (!name_valid(name) || !names.insert(name).second) fail("invalid or duplicate field");
                    node->names.push_back(std::move(name));
                }
                node->children.push_back(nested_source(parser.group(), depth + 1));
            }
        } else if (command == "qget" || command == "qown" || command == "qset" || command == "qsend") {
            node->op = command == "qget" ? Op::get : command == "qown" ? Op::own :
                       command == "qset" ? Op::set : Op::send;
            node->children.push_back(nested(depth + 1));
            node->text = group();
            if (!name_valid(node->text)) fail("invalid field name");
            if (node->op == Op::set || node->op == Op::send) node->children.push_back(nested(depth + 1));
        } else if (command == "qprototype" || command == "qclearprototype") {
            node->op = command == "qprototype" ? Op::prototype : Op::clear_prototype;
            node->children.push_back(nested(depth + 1));
            if (node->op == Op::prototype) node->children.push_back(nested(depth + 1));
        } else if (command == "qreceive") {
            node->op = Op::receive;
            node->children.push_back(nested(depth + 1));
            node->text = group();
            if (!name_valid(node->text)) fail("invalid receiver name");
            auto list = group();
            Parser parser(list);
            std::set<std::string> names{node->text};
            while (true) {
                parser.whitespace();
                if (parser.pos_ == list.size()) break;
                if (node->names.size() >= 512) fail("receive binding limit");
                auto field = std::string(parser.group()), name = std::string(parser.group());
                if (!name_valid(field) || !name_valid(name) || !names.insert(name).second)
                    fail("invalid or duplicate receive binding");
                node->names.push_back(std::move(field));
                node->names.push_back(std::move(name));
            }
            node->children.push_back(nested(depth + 1));
        } else if (command == "qcase") {
            node->op = Op::match;
            node->children.push_back(nested(depth + 1));
            auto list = group();
            Parser parser(list);
            std::set<std::string> tags;
            while (true) {
                parser.whitespace();
                if (parser.pos_ == list.size()) break;
                if (node->names.size() == 256) fail("case branch limit");
                auto tag = std::string(parser.group());
                if (!name_valid(tag) || !tags.insert(tag).second) fail("invalid or duplicate case tag");
                node->names.push_back(std::move(tag));
                auto pattern = parser.group();
                Parser bindings(pattern);
                std::vector<std::string> variables;
                std::set<std::string> seen;
                while (true) {
                    bindings.whitespace();
                    if (bindings.pos_ == pattern.size()) break;
                    auto name = std::string(bindings.group());
                    if (variables.size() == 256 || !name_valid(name) || !seen.insert(name).second)
                        fail("invalid or duplicate case binding");
                    variables.push_back(std::move(name));
                }
                node->patterns.push_back(std::move(variables));
                node->children.push_back(nested_source(parser.group(), depth + 1));
            }
            if (node->names.empty()) fail("empty case expression");
        } else {
            std::size_t count = 2;
            if (command == "qcall") node->op = Op::apply;
            else if (command == "qconcat") node->op = Op::concat;
            else if (command == "concat") node->op = Op::string_concat;
            else if (command == "len" || command == "size") {
                node->op = command == "len" ? Op::length : Op::size;
                count = 1;
            }
            else if (command == "qadd") node->op = Op::add;
            else if (command == "qmul") node->op = Op::multiply;
            else if (command == "qifzero") { node->op = Op::ifzero; count = 3; }
            else fail("unknown function expression");
            for (std::size_t i = 0; i < count; ++i) {
                whitespace();
                if ((node->op == Op::string_concat || node->op == Op::length || node->op == Op::size) &&
                    pos_ < source_.size() && source_[pos_] == '(')
                    node->children.push_back(expression(depth + 1));
                else node->children.push_back(nested(depth + 1));
            }
        }
        return node;
    }
    std::string_view source_;
    std::shared_ptr<const std::string> owner_;
    std::size_t pos_ = 0, remaining_ = max_nodes;
};

struct Environment;
struct Closure {
    Expr lambda;
    std::shared_ptr<const Environment> environment;
};
using Value = records::Value;
struct Environment {
    Value::Fields bindings;
    std::shared_ptr<const Environment> parent;
};

std::shared_ptr<const Environment> lexical_scope(Value::Fields bindings,
                                                  std::shared_ptr<const Environment> parent = {}) {
    return std::make_shared<Environment>(Environment{std::move(bindings), std::move(parent)});
}

std::string require_text(const Value& value) {
    if (value.kind() != Value::Kind::Text && value.kind() != Value::Kind::String)
        throw std::runtime_error("non-text or function value used where text was required");
    return value.as_text();
}
std::int64_t as_integer(const Value& value) {
    if (value.kind() == Value::Kind::Integer) return value.as_integer();
    const auto text = require_text(value);
    std::int64_t number;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
        throw std::runtime_error("function arithmetic requires an integer");
    return number;
}
std::size_t scalar_count(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t at = 0; at < text.size(); ++count) {
        auto width = utf8_width(text, at);
        if (!width || text[at] == '\0') throw std::runtime_error("invalid UTF-8 string");
        at += width;
    }
    return count;
}
}

struct Functions::Impl {
    std::map<std::string, Value> globals;
    std::vector<Value> objects;
    std::vector<Value> loaded_values;
    std::size_t remaining = 100000;

    ~Impl() {
        // Break document-owned object cycles, including closures capturing records.
        for (auto& object : objects) {
            object.clear_fields();
            object.clear_prototype();
        }
        globals.clear();
        // Release restored immutable values in reverse dependency order.
        while (!loaded_values.empty()) loaded_values.pop_back();
    }

    Value apply(const Value& callable, Value argument, std::size_t depth) {
        if (callable.kind() != Value::Kind::Opaque || callable.opaque_type() != "Closure")
            throw std::runtime_error("attempted to call a non-function value");
        const auto fn = std::static_pointer_cast<const Closure>(callable.opaque_object());
        auto scope = lexical_scope({{fn->lambda->text, std::move(argument)}}, fn->environment);
        return eval(fn->lambda->children[0], std::move(scope), depth + 1);
    }
    Value eval(const Expr& expr, std::shared_ptr<const Environment> env, std::size_t depth) {
        if (!remaining) throw std::length_error("function evaluation limit exceeded");
        --remaining;
        if (depth >= max_depth) throw std::length_error("function call nesting limit exceeded");
        auto child = [&](std::size_t index) { return eval(expr->children[index], env, depth + 1); };
        switch (expr->op) {
        case Op::text:
            return Value::text(expr->text);
        case Op::string:
            (void)scalar_count(expr->text);
            return Value::string(expr->text);
        case Op::variable:
            for (auto scope = env; scope; scope = scope->parent)
                if (const auto found = scope->bindings.find(expr->text); found != scope->bindings.end())
                    return found->second;
            if (auto found = globals.find(expr->text); found != globals.end()) return found->second;
            throw std::runtime_error("undefined function variable: " + expr->text);
        case Op::lambda:
            return Value::opaque("Closure", std::make_shared<Closure>(Closure{expr, std::move(env)}));
        case Op::let: {
            auto value = child(0);
            auto scope = lexical_scope({{expr->text, std::move(value)}}, std::move(env));
            return eval(expr->children[1], std::move(scope), depth + 1);
        }
        case Op::apply: {
            auto callable = child(0);
            auto argument = child(1);
            return apply(callable, std::move(argument), depth);
        }
        case Op::concat:
        case Op::string_concat: {
            const auto lhs = child(0);
            const auto rhs = child(1);
            auto text = [&](const Value& value) {
                if (expr->op == Op::concat && value.kind() == Value::Kind::Integer)
                    return std::to_string(value.as_integer());
                return require_text(value);
            };
            auto left = text(lhs);
            auto right = text(rhs);
            if (right.size() > max_bytes - left.size()) throw std::length_error("function result exceeds limit");
            left += right;
            if (expr->op == Op::string_concat || lhs.kind() == Value::Kind::String || rhs.kind() == Value::Kind::String) {
                (void)scalar_count(left);
                return Value::string(std::move(left));
            }
            return Value::text(std::move(left));
        }
        case Op::length:
        case Op::size: {
            const auto value = child(0);
            const auto text = require_text(value);
            const auto length = scalar_count(text);
            return Value::integer(expr->op == Op::length ? length : text.size());
        }
        case Op::add:
        case Op::multiply: {
            const auto a = as_integer(child(0)), b = as_integer(child(1));
            std::int64_t result;
            const bool overflow = expr->op == Op::add ? __builtin_add_overflow(a, b, &result)
                                                     : __builtin_mul_overflow(a, b, &result);
            if (overflow) throw std::overflow_error("function arithmetic overflow");
            return Value::integer(result);
        }
        case Op::ifzero:
            return child(as_integer(child(0)) == 0 ? 1 : 2);
        case Op::record: {
            if (objects.size() == 10000) throw std::length_error("record allocation limit exceeded");
            Value::Fields fields;
            for (std::size_t i = 0; i < expr->names.size(); ++i) fields.emplace(expr->names[i], child(i));
            auto result = Value::record(std::move(fields));
            objects.push_back(result);
            return result;
        }
        case Op::get: return child(0).field(expr->text);
        case Op::own: return child(0).own_field(expr->text);
        case Op::set: {
            auto object = child(0);
            auto value = child(1);
            if (!object.has_own(expr->text) && object.fields().size() == 256)
                throw std::length_error("record field limit exceeded");
            object.set_field(expr->text, std::move(value));
            return object;
        }
        case Op::prototype: {
            auto object = child(0);
            object.set_prototype(child(1));
            return object;
        }
        case Op::clear_prototype: {
            auto object = child(0);
            object.clear_prototype();
            return object;
        }
        case Op::send: {
            auto receiver = child(0);
            auto callable = receiver.field(expr->text);
            auto argument = child(1);
            auto bound = apply(callable, receiver, depth + 1);
            return apply(bound, std::move(argument), depth + 1);
        }
        case Op::receive: {
            auto receiver = child(0);
            (void)receiver.fields();
            Value::Fields bindings{{expr->text, receiver}};
            for (std::size_t i = 0; i < expr->names.size(); i += 2)
                bindings.emplace(expr->names[i + 1], receiver.field(expr->names[i]));
            return eval(expr->children[1], lexical_scope(std::move(bindings), env), depth + 1);
        }
        case Op::variant: {
            Value::Payload payload;
            for (std::size_t i = 0; i < expr->children.size(); ++i) payload.push_back(child(i));
            return Value::variant(expr->text, std::move(payload));
        }
        case Op::match: {
            auto variant = child(0);
            const auto& tag = variant.tag();
            for (std::size_t i = 0; i < expr->names.size(); ++i) if (expr->names[i] == tag) {
                const auto& names = expr->patterns[i];
                const auto& payload = variant.payload();
                if (names.size() != payload.size()) throw std::runtime_error("variant case arity mismatch");
                Value::Fields bindings;
                for (std::size_t j = 0; j < names.size(); ++j)
                    bindings.emplace(names[j], payload[j]);
                return eval(expr->children[i + 1], lexical_scope(std::move(bindings), env), depth + 1);
            }
            throw std::runtime_error("no case for variant: " + tag);
        }
        }
        throw std::runtime_error("invalid function expression");
    }
};

Functions::Functions() : impl_(std::make_unique<Impl>()) {}
Functions::~Functions() = default;

void Functions::define(std::string_view name, std::string_view expression) {
    if (!name_valid(name)) throw std::invalid_argument("invalid function binding name");
    auto parsed = Parser(expression).parse();
    auto value = impl_->eval(parsed, {}, 0);
    if (!impl_->globals.contains(std::string(name)) && impl_->globals.size() >= 10000)
        throw std::length_error("function binding limit exceeded");
    impl_->globals.insert_or_assign(std::string(name), std::move(value));
}

std::string Functions::evaluate(std::string_view expression) {
    return output(expression).text;
}

Functions::Output Functions::output(std::string_view expression) {
    auto value = impl_->eval(Parser(expression).parse(), {}, 0);
    if (value.kind() == Value::Kind::Integer) return {std::to_string(value.as_integer()), false};
    return {require_text(value), value.kind() == Value::Kind::String};
}

void Functions::execute(std::string_view expression) {
    (void)impl_->eval(Parser(expression).parse(), {}, 0);
}

void Functions::dump(format_io::Writer& out) const {
    // Number values by identity so aliases, prototype links and slot cycles survive.
    std::map<const void*, std::uint32_t> ids;
    std::vector<Value> values;
    auto id = [&](const Value& value) {
        const auto [entry, added] = ids.try_emplace(value.identity(), values.size() + 1);
        if (added) {
            if (values.size() == max_nodes) throw std::length_error("format value limit");
            values.push_back(value);
        }
        return entry->second;
    };
    auto bindings = [&](const auto& map) {
        out.number(map.size());
        for (const auto& [name, value] : map) {
            out.text(name);
            out.number(id(value));
        }
    };
    bindings(impl_->globals);
    // Zero terminates the table; value references are one-based.
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto value = values[i];
        out.number(static_cast<unsigned>(value.kind()) + 1);
        switch (value.kind()) {
        case Value::Kind::Text:
        case Value::Kind::String:
            out.text(value.as_text());
            break;
        case Value::Kind::Integer:
            out.integer(value.as_integer());
            break;
        case Value::Kind::Record:
            out.number(value.has_prototype() ? id(value.prototype()) : 0);
            bindings(value.fields());
            break;
        case Value::Kind::Variant:
            out.text(value.tag());
            out.number(value.payload().size());
            for (const auto& item : value.payload()) out.number(id(item));
            break;
        case Value::Kind::Opaque: {
            const auto closure = std::static_pointer_cast<const Closure>(value.opaque_object());
            out.text(closure->lambda->lambda_source);
            std::map<std::string, Value> captures;
            for (auto scope = closure->environment; scope; scope = scope->parent)
                for (const auto& [name, captured] : scope->bindings) captures.try_emplace(name, captured);
            if (captures.size() > 32768) throw std::length_error("format capture limit");
            bindings(captures);
            break;
        }
        }
    }
    out.number(0);
}

void Functions::load(format_io::Reader& in) {
    using Ref = std::uint32_t;
    using Refs = std::map<std::string, Ref>;
    struct Entry {
        Value::Kind kind;
        std::string text;
        std::int64_t integer = 0;
        Ref prototype = 0;
        Refs bindings;
        std::vector<Ref> payload;
        std::optional<Value> value;
        std::size_t waiting = 0;
        std::vector<Ref> dependents;
        explicit Entry(Value::Kind kind) : kind(kind) {}
    };
    auto read_bindings = [&](unsigned limit) {
        Refs result;
        for (auto count = in.number(limit); count; --count) {
            auto name = in.text();
            auto ref = in.number(max_nodes);
            if (!name_valid(name) || !ref || !result.emplace(std::move(name), ref).second)
                format_io::invalid();
        }
        return result;
    };
    auto globals = read_bindings(10000);
    std::vector<Entry> entries;
    auto restored = std::make_unique<Impl>();
    while (const auto code = in.number(static_cast<unsigned>(Value::Kind::Integer) + 1)) {
        if (entries.size() == max_nodes) format_io::invalid();
        auto& entry = entries.emplace_back(static_cast<Value::Kind>(code - 1));
        switch (entry.kind) {
        case Value::Kind::Text:
        case Value::Kind::String:
            entry.text = in.text();
            (void)scalar_count(entry.text);
            entry.value = entry.kind == Value::Kind::Text ? Value::text(std::move(entry.text))
                                                          : Value::string(std::move(entry.text));
            break;
        case Value::Kind::Integer:
            entry.value = Value::integer(in.integer());
            break;
        case Value::Kind::Record:
            if (restored->objects.size() == 10000) format_io::invalid();
            entry.value = Value::record({});
            restored->objects.push_back(*entry.value);
            entry.prototype = in.number(max_nodes);
            entry.bindings = read_bindings(256);
            break;
        case Value::Kind::Variant:
            entry.text = in.text();
            if (!name_valid(entry.text)) format_io::invalid();
            for (auto count = in.number(256); count; --count) entry.payload.push_back(in.number(max_nodes));
            break;
        case Value::Kind::Opaque:
            entry.text = in.text();
            entry.bindings = read_bindings(32768);
            break;
        }
    }
    auto by_ref = [&](Ref ref) -> Entry& {
        if (!ref || ref > entries.size()) format_io::invalid();
        return entries[ref - 1];
    };
    auto resolve = [&](Ref ref) -> const Value& {
        auto& value = by_ref(ref).value;
        if (!value) format_io::invalid();
        return *value;
    };
    // Records are already allocated. Topologically resolve only immutable
    // dependencies, without recursion through arbitrarily long saved chains.
    std::vector<Ref> ready;
    std::size_t pending = 0;
    for (Ref ref = 1; ref <= entries.size(); ++ref) {
        auto& entry = by_ref(ref);
        if (entry.value) continue;
        ++pending;
        auto depend = [&](Ref other) {
            auto& target = by_ref(other);
            if (!target.value) {
                target.dependents.push_back(ref);
                ++entry.waiting;
            }
        };
        for (auto item : entry.payload) depend(item);
        for (const auto& binding : entry.bindings) depend(binding.second);
        if (!entry.waiting) ready.push_back(ref);
    }
    for (std::size_t i = 0; i < ready.size(); ++i) {
        auto& entry = by_ref(ready[i]);
        if (entry.kind == Value::Kind::Variant) {
            Value::Payload payload;
            for (auto item : entry.payload) payload.push_back(resolve(item));
            entry.value = Value::variant(entry.text, std::move(payload));
        } else {
            (void)scalar_count(entry.text);
            auto lambda = Parser(entry.text).parse();
            if (lambda->op != Op::lambda) format_io::invalid();
            Value::Fields bindings;
            for (const auto& [name, item] : entry.bindings)
                bindings.emplace(name, resolve(item));
            entry.value = Value::opaque("Closure", std::make_shared<Closure>(Closure{
                std::move(lambda), lexical_scope(std::move(bindings))
            }));
        }
        restored->loaded_values.push_back(*entry.value);
        for (auto dependent : entry.dependents)
            if (!--by_ref(dependent).waiting) ready.push_back(dependent);
    }
    if (pending != ready.size()) format_io::invalid();
    for (auto& entry : entries) if (entry.kind == Value::Kind::Record) {
        if (entry.prototype) entry.value->set_prototype(resolve(entry.prototype));
        for (const auto& [name, ref] : entry.bindings)
            entry.value->set_field(name, resolve(ref));
    }
    for (const auto& [name, ref] : globals) restored->globals.emplace(name, resolve(ref));
    impl_ = std::move(restored);
}
}
