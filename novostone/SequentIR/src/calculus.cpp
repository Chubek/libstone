#include "calculus_nodes.hpp"

#include <algorithm>
#include <array>
#include <deque>
#include <string_view>
#include <utility>
#include <variant>

namespace sequentir::calculus {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw Error(message);
}

void match(const Type& actual, const Type& expected) {
    if (actual != expected)
        throw Error("calculus type mismatch: expected " + expected.str() + ", got " + actual.str());
}

Usage combine(Usage left, Usage right) {
    if (left == Usage::linear || right == Usage::linear) return Usage::linear;
    if (left == Usage::affine || right == Usage::affine) return Usage::affine;
    return Usage::unrestricted;
}

} // namespace

struct Type::Parts {
    Type first;
    std::optional<Type> second;
    Usage usage;
};

Type::Type(sequentir::Type scalar) : scalar_(std::move(scalar)) {
    try {
        scalar_.str();
    } catch (const std::invalid_argument& error) {
        throw Error(error.what());
    }
}

Type::Type(Kind kind) : kind_(kind) {}
Type::Type(Kind kind, Type first) : kind_(kind),
    parts_(std::make_shared<const Parts>(Parts{std::move(first), std::nullopt, Usage::unrestricted})) {}
Type::Type(Kind kind, Type first, Type second) : kind_(kind) {
    auto usage = kind == Kind::product || kind == Kind::sum
        ? combine(first.usage(), second.usage()) : Usage::unrestricted;
    parts_ = std::make_shared<const Parts>(Parts{std::move(first), std::move(second), usage});
}
Type Type::unit() { return Type(Kind::unit); }
Type Type::arrow(Type domain, Type codomain) { return Type(Kind::arrow, std::move(domain), std::move(codomain)); }
Type Type::product(Type left, Type right) { return Type(Kind::product, std::move(left), std::move(right)); }
Type Type::sum(Type left, Type right) { return Type(Kind::sum, std::move(left), std::move(right)); }
Type Type::tensor(Type left, Type right) { return Type(Kind::tensor, std::move(left), std::move(right)); }
Type Type::tensor_unit() { return Type(Kind::tensor_unit); }
Type Type::plus(Type left, Type right) { return Type(Kind::plus, std::move(left), std::move(right)); }
Type Type::with(Type left, Type right) { return Type(Kind::with, std::move(left), std::move(right)); }
Type Type::linear_arrow(Type domain, Type codomain) {
    return Type(Kind::linear_arrow, std::move(domain), std::move(codomain));
}
Type Type::bang(Type payload) { return Type(Kind::bang, std::move(payload)); }

const sequentir::Type& Type::scalar() const {
    require(kind_ == Kind::scalar, "calculus type is not a scalar");
    return scalar_;
}

const Type& Type::first() const {
    require(bool(parts_), "calculus type has no first component");
    return parts_->first;
}

const Type& Type::second() const {
    require(parts_ && parts_->second, "calculus type has no second component");
    return *parts_->second;
}

Usage Type::usage() const {
    switch (kind_) {
    case Kind::scalar: return scalar_.usage;
    case Kind::tensor: case Kind::tensor_unit: case Kind::plus: case Kind::with: case Kind::linear_arrow:
        return Usage::linear;
    case Kind::product: case Kind::sum:
        require(bool(parts_), "calculus type has no components");
        return parts_->usage;
    case Kind::unit: case Kind::arrow: case Kind::bang:
        return Usage::unrestricted;
    }
    throw Error("invalid calculus type");
}

std::string Type::str() const {
    switch (kind_) {
    case Kind::scalar: return scalar_.str();
    case Kind::unit: return "1";
    case Kind::arrow: return "(" + first().str() + " -> " + second().str() + ")";
    case Kind::product: return "(" + first().str() + " * " + second().str() + ")";
    case Kind::sum: return "(" + first().str() + " + " + second().str() + ")";
    case Kind::tensor: return "(" + first().str() + " tensor " + second().str() + ")";
    case Kind::tensor_unit: return "tensor-unit";
    case Kind::plus: return "(" + first().str() + " oplus " + second().str() + ")";
    case Kind::with: return "(" + first().str() + " & " + second().str() + ")";
    case Kind::linear_arrow: return "(" + first().str() + " -o " + second().str() + ")";
    case Kind::bang: return "!" + first().str();
    }
    throw Error("invalid calculus type");
}

bool Type::operator==(const Type& other) const {
    if (kind_ != other.kind_) return false;
    if (kind_ == Kind::scalar) return scalar_ == other.scalar_;
    if (parts_ == other.parts_) return true;
    return parts_ && other.parts_ && parts_->first == other.parts_->first &&
           parts_->second == other.parts_->second;
}

namespace {
using namespace detail;

Producer producer(Type type, ProducerForm form) {
    return std::make_shared<const ProducerNode>(ProducerNode{std::move(type), std::move(form)});
}

Consumer consumer(Type type, ConsumerForm form) {
    return std::make_shared<const ConsumerNode>(ConsumerNode{std::move(type), std::move(form)});
}

const Type& bool_type() {
    static const Type type(sequentir::Type::parse("bool"));
    return type;
}

const Type& word_type() {
    static const Type type;
    return type;
}

const Type& annotation(const Producer& term) {
    require(bool(term), "missing calculus producer");
    return term->type;
}

const Type& annotation(const Consumer& term) {
    require(bool(term), "missing calculus consumer");
    return term->type;
}

} // namespace

Type type_of(const Producer& term) { return annotation(term); }
Type type_of(const Consumer& term) { return annotation(term); }

Producer variable(Binding binding) {
    return producer(std::move(binding.type), Variable{std::move(binding.name)});
}
Producer u32(std::uint32_t number) { return producer(word_type(), Literal{number}); }
Producer boolean(bool value) { return producer(bool_type(), Literal{value}); }
Producer lambda(Binding parameter, Producer body) {
    auto type = Type::arrow(parameter.type, annotation(body));
    return producer(std::move(type), Lambda{std::move(parameter), std::move(body)});
}
Producer mu(Binding continuation, Command body) {
    auto type = continuation.type;
    return producer(std::move(type), Mu{std::move(continuation), std::move(body)});
}
Producer unit() { return producer(Type::unit(), Unit{}); }
Producer pair(Producer left, Producer right) {
    auto type = Type::product(annotation(left), annotation(right));
    return producer(std::move(type), Pair{std::move(left), std::move(right)});
}
Producer inject_left(Producer left, Type right) {
    auto type = Type::sum(annotation(left), std::move(right));
    return producer(std::move(type), Injection{Side::left, std::move(left)});
}
Producer inject_right(Type left, Producer right) {
    auto type = Type::sum(std::move(left), annotation(right));
    return producer(std::move(type), Injection{Side::right, std::move(right)});
}
Producer primitive(std::string operation, std::vector<Producer> operands, sequentir::Type result) {
    return producer(Type(std::move(result)), Primitive{std::move(operation), std::move(operands)});
}

Consumer covariable(Binding binding) {
    return consumer(std::move(binding.type), Covariable{std::move(binding.name)});
}
Consumer halt(Type type) { return consumer(std::move(type), Halt{}); }
Consumer apply(Producer argument, Consumer result) {
    auto type = Type::arrow(annotation(argument), annotation(result));
    return consumer(std::move(type), Apply{std::move(argument), std::move(result)});
}
Consumer mu_tilde(Binding parameter, Command body) {
    auto type = parameter.type;
    return consumer(std::move(type), MuTilde{std::move(parameter), std::move(body)});
}
Consumer split(Binding left, Binding right, Command body) {
    auto type = Type::product(left.type, right.type);
    return consumer(std::move(type), Split{std::move(left), std::move(right), std::move(body)});
}
Consumer cases(Binding left, Command on_left, Binding right, Command on_right) {
    auto type = Type::sum(left.type, right.type);
    return consumer(std::move(type), Cases{std::move(left), std::move(on_left),
                                         std::move(right), std::move(on_right)});
}
Consumer discard_unit(Command body) { return consumer(Type::unit(), DiscardUnit{std::move(body)}); }
Consumer branch(Command on_true, Command on_false) {
    return consumer(bool_type(), Branch{std::move(on_true), std::move(on_false)});
}

Producer tensor(Producer left, Producer right) {
    auto type = Type::tensor(annotation(left), annotation(right));
    return producer(std::move(type), Pair{std::move(left), std::move(right)});
}
Producer tensor_unit() { return producer(Type::tensor_unit(), Unit{}); }
Producer plus_left(Producer left, Type right) {
    auto type = Type::plus(annotation(left), std::move(right));
    return producer(std::move(type), Injection{Side::left, std::move(left)});
}
Producer plus_right(Type left, Producer right) {
    auto type = Type::plus(std::move(left), annotation(right));
    return producer(std::move(type), Injection{Side::right, std::move(right)});
}
Producer with(Producer left, Producer right) {
    auto type = Type::with(annotation(left), annotation(right));
    return producer(std::move(type), With{std::move(left), std::move(right)});
}
Producer linear_lambda(Binding parameter, Producer body) {
    auto type = Type::linear_arrow(parameter.type, annotation(body));
    return producer(std::move(type), Lambda{std::move(parameter), std::move(body)});
}
Producer promote(Producer body) {
    auto type = Type::bang(annotation(body));
    return producer(std::move(type), Promote{std::move(body)});
}

Consumer split_tensor(Binding left, Binding right, Command body) {
    auto type = Type::tensor(left.type, right.type);
    return consumer(std::move(type), Split{std::move(left), std::move(right), std::move(body)});
}
Consumer discard_tensor_unit(Command body) {
    return consumer(Type::tensor_unit(), DiscardUnit{std::move(body)});
}
Consumer plus_cases(Binding left, Command on_left, Binding right, Command on_right) {
    auto type = Type::plus(left.type, right.type);
    return consumer(std::move(type), Cases{std::move(left), std::move(on_left),
                                         std::move(right), std::move(on_right)});
}
Consumer project_left(Consumer result, Type right) {
    auto type = Type::with(annotation(result), std::move(right));
    return consumer(std::move(type), Project{Side::left, std::move(result)});
}
Consumer project_right(Type left, Consumer result) {
    auto type = Type::with(std::move(left), annotation(result));
    return consumer(std::move(type), Project{Side::right, std::move(result)});
}
Consumer linear_apply(Producer argument, Consumer result) {
    auto type = Type::linear_arrow(annotation(argument), annotation(result));
    return consumer(std::move(type), Apply{std::move(argument), std::move(result)});
}
Consumer derelict(Consumer result) {
    auto type = Type::bang(annotation(result));
    return consumer(std::move(type), Derelict{std::move(result)});
}

Command cut(Producer term, Consumer continuation) {
    return std::make_shared<const CommandNode>(CommandNode{std::move(term), std::move(continuation)});
}

namespace {

enum class Opcode { copy, acquire, release, add, sub, mul, bit_and, bit_or, bit_xor,
                    shl, shr, eq, ne, lt, le, gt, ge };
struct Operation {
    std::string_view name;
    Opcode code;
    std::size_t arity;
    bool comparison = false;
};
const Operation& operation(std::string_view name) {
    static constexpr Operation operations[] = {
        {"copy", Opcode::copy, 1}, {"acquire", Opcode::acquire, 1}, {"release", Opcode::release, 1},
        {"add", Opcode::add, 2}, {"sub", Opcode::sub, 2}, {"mul", Opcode::mul, 2},
        {"and", Opcode::bit_and, 2}, {"or", Opcode::bit_or, 2}, {"xor", Opcode::bit_xor, 2},
        {"shl", Opcode::shl, 2}, {"shr", Opcode::shr, 2},
        {"eq", Opcode::eq, 2, true}, {"ne", Opcode::ne, 2, true}, {"lt", Opcode::lt, 2, true},
        {"le", Opcode::le, 2, true}, {"gt", Opcode::gt, 2, true}, {"ge", Opcode::ge, 2, true}
    };
    for (const auto& candidate : operations)
        if (candidate.name == name) return candidate;
    throw Error("unknown calculus primitive: " + std::string(name));
}

void check_operation(const Operation& op, const std::vector<sequentir::Type>& operands,
                     const sequentir::Type& result) {
    const auto& input = operands[0];
    switch (op.code) {
    case Opcode::copy:
        require(input == result, "calculus copy must preserve type");
        return;
    case Opcode::acquire:
        require(input.storage == result.storage && input.usage == Usage::unrestricted &&
                result.usage != Usage::unrestricted, "calculus acquire requires a qualified result");
        return;
    case Opcode::release:
        require(input.storage == result.storage && input.usage != Usage::unrestricted &&
                result.usage == Usage::unrestricted, "calculus release requires a qualified operand");
        return;
    default:
        require(input == word_type().scalar() && operands[1] == word_type().scalar() &&
                result == (op.comparison ? bool_type() : word_type()).scalar(),
                "invalid calculus binary primitive signature");
    }
}

std::uint32_t calculate(Opcode op, std::uint32_t x, std::uint32_t y) {
    switch (op) {
    case Opcode::copy: case Opcode::acquire: case Opcode::release: return x;
    case Opcode::add: return x + y;
    case Opcode::sub: return x - y;
    case Opcode::mul: return x * y;
    case Opcode::bit_and: return x & y;
    case Opcode::bit_or: return x | y;
    case Opcode::bit_xor: return x ^ y;
    case Opcode::shl: return x << (y & 31);
    case Opcode::shr: return x >> (y & 31);
    case Opcode::eq: return x == y;
    case Opcode::ne: return x != y;
    case Opcode::lt: return x < y;
    case Opcode::le: return x <= y;
    case Opcode::gt: return x > y;
    case Opcode::ge: return x >= y;
    }
    throw Error("invalid calculus primitive opcode");
}

struct Depth {
    std::size_t& levels;
    Depth(std::size_t& current, std::size_t& remaining) : levels(current) {
        require(levels < 512, "calculus syntax depth exceeds 512");
        require(remaining != 0, "calculus checking exceeds 1000000 syntax and type visits");
        ++levels;
        --remaining;
    }
    ~Depth() { --levels; }
};

class Checker {
    struct Local {
        Binding binding;
        bool used = false;
    };
    const Program& program_;
    TypeOracle* oracle_;
    std::vector<Local> variables_;
    std::vector<Binding> continuations_;
    std::size_t resource_floor_ = 0, continuation_floor_ = 0;
    const char* capture_rule_ = nullptr;
    std::size_t depth_ = 0;
    std::size_t remaining_ = 1000000;
    bool allow_halt_ = true;
    bool restricted_ = false;

    bool structured() const { return program_.discipline == Discipline::structured; }

    void check_type(const Type& type) {
        Depth depth(depth_, remaining_);
        switch (type.kind()) {
        case Type::Kind::scalar:
            if (type.usage() != Usage::unrestricted) {
                require(structured(), "qualified calculus types require the structured discipline");
                restricted_ = true;
            }
            break;
        case Type::Kind::unit:
            break;
        case Type::Kind::tensor_unit:
            require_linear_logic();
            break;
        case Type::Kind::bang:
            require_linear_logic();
            check_type(type.first());
            break;
        case Type::Kind::tensor: case Type::Kind::plus: case Type::Kind::with: case Type::Kind::linear_arrow:
            require_linear_logic();
            [[fallthrough]];
        case Type::Kind::arrow: case Type::Kind::product: case Type::Kind::sum:
            check_type(type.first());
            check_type(type.second());
            break;
        }
    }

    void require_linear_logic() {
        require(structured(), "linear logical types require the structured discipline");
        restricted_ = true;
    }

    void bind(const Binding& binding) {
        require(!binding.name.empty(), "empty calculus variable name");
        variables_.push_back({binding, false});
    }

    void unbind() {
        const auto& local = variables_.back();
        if (local.binding.type.usage() == Usage::linear && !local.used)
            throw Error("unused linear calculus variable: " + local.binding.name);
        variables_.pop_back();
    }

    template<class Left, class Right>
    void alternatives(Left left, Right right) {
        auto initial = variables_;
        left();
        auto after_left = std::move(variables_);
        variables_ = std::move(initial);
        right();
        for (std::size_t i = 0; i < variables_.size(); ++i) {
            auto& local = variables_[i];
            if (local.binding.type.usage() == Usage::linear && local.used != after_left[i].used)
                throw Error("branches use linear calculus variable differently: " + local.binding.name);
            local.used = local.used || after_left[i].used;
        }
    }

    template<class Body>
    void check_deferred(Body body) {
        auto floor = continuation_floor_;
        auto allow_halt = allow_halt_;
        // The continuation supplied at elimination is not in the body's lexical scope.
        continuation_floor_ = continuations_.size();
        allow_halt_ = false;
        body();
        allow_halt_ = allow_halt;
        continuation_floor_ = floor;
    }

    template<class Body>
    void check_unrestricted_captures(const char* rule, Body body) {
        auto floor = resource_floor_;
        auto previous_rule = capture_rule_;
        resource_floor_ = variables_.size();
        capture_rule_ = rule;
        body();
        resource_floor_ = floor;
        capture_rule_ = previous_rule;
    }

    void check(const Producer& term) {
        Depth depth(depth_, remaining_);
        check_type(annotation(term));
        std::visit([&](const auto& form) { check_producer(term->type, form); }, term->form);
    }

    void check(const Consumer& term) {
        Depth depth(depth_, remaining_);
        check_type(annotation(term));
        std::visit([&](const auto& form) { check_consumer(term->type, form); }, term->form);
    }

    void check(const Command& command) {
        Depth depth(depth_, remaining_);
        require(bool(command), "missing calculus command");
        check(command->producer);
        check(command->consumer);
        const auto& type = annotation(command->producer);
        match(type, annotation(command->consumer));
        if (oracle_ && type.kind() == Type::Kind::scalar)
            oracle_->compatible(type.scalar(), annotation(command->consumer).scalar());
    }

    void check_producer(const Type& type, const Variable& variable) {
        for (std::size_t i = variables_.size(); i > 0; --i) {
            auto& local = variables_[i - 1];
            if (local.binding.name != variable.name) continue;
            match(type, local.binding.type);
            if (type.usage() != Usage::unrestricted) {
                if (i - 1 < resource_floor_)
                    throw Error(std::string(capture_rule_) + " captures a qualified calculus variable: " + variable.name);
                if (local.used) throw Error("reused qualified calculus variable: " + variable.name);
                local.used = true;
            }
            return;
        }
        throw Error("unbound calculus variable: " + variable.name);
    }

    void check_producer(const Type&, const Literal&) {}
    void check_producer(const Type&, const Unit&) {}

    void check_producer(const Type& type, const Lambda& lambda) {
        auto body = [&] {
            bind(lambda.parameter);
            check(lambda.body);
            unbind();
        };
        check_deferred([&] {
            if (type.kind() == Type::Kind::arrow)
                check_unrestricted_captures("lambda", body);
            else
                body();
        });
    }

    void check_producer(const Type&, const Mu& mu) {
        require(!mu.continuation.name.empty(), "empty calculus covariable name");
        auto allow_halt = allow_halt_;
        allow_halt_ = false;
        continuations_.push_back(mu.continuation);
        check(mu.body);
        continuations_.pop_back();
        allow_halt_ = allow_halt;
    }

    void check_producer(const Type&, const Pair& pair) {
        check(pair.left);
        check(pair.right);
    }

    void check_producer(const Type&, const Injection& injection) { check(injection.payload); }

    void check_producer(const Type&, const With& choice) {
        check_deferred([&] {
            alternatives([&] { check(choice.left); }, [&] { check(choice.right); });
        });
    }

    void check_producer(const Type&, const Promote& promotion) {
        check_deferred([&] {
            check_unrestricted_captures("promotion", [&] { check(promotion.body); });
        });
    }

    void check_producer(const Type& type, const Primitive& primitive) {
        const auto& op = operation(primitive.operation);
        require(primitive.operands.size() == op.arity, "wrong calculus primitive arity");
        std::vector<sequentir::Type> operands;
        for (const auto& operand : primitive.operands) {
            check(operand);
            operands.push_back(annotation(operand).scalar());
        }
        check_operation(op, operands, type.scalar());
        if (oracle_) oracle_->primitive(primitive.operation, operands, type.scalar());
    }

    void check_consumer(const Type& type, const Covariable& variable) {
        auto found = std::find_if(continuations_.rbegin(), continuations_.rend(),
                                 [&](const Binding& binding) { return binding.name == variable.name; });
        if (found == continuations_.rend()) throw Error("unbound calculus covariable: " + variable.name);
        if (structured() && (found != continuations_.rbegin() || continuations_.size() == continuation_floor_))
            throw Error("nonlocal continuation in structured calculus: " + variable.name);
        match(type, found->type);
    }

    void check_consumer(const Type& type, const Halt&) {
        require(!structured() || allow_halt_, "nonlocal halt in structured calculus");
        match(type, program_.result);
    }

    void check_consumer(const Type&, const Apply& apply) {
        check(apply.argument);
        check(apply.result);
    }

    void check_consumer(const Type&, const MuTilde& binding) {
        bind(binding.parameter);
        check(binding.body);
        unbind();
    }

    void check_consumer(const Type&, const Split& split) {
        require(split.left.name != split.right.name, "duplicate calculus split binder");
        bind(split.left);
        bind(split.right);
        check(split.body);
        unbind();
        unbind();
    }

    void check_consumer(const Type&, const Cases& cases) {
        alternatives([&] {
            bind(cases.left);
            check(cases.on_left);
            unbind();
        }, [&] {
            bind(cases.right);
            check(cases.on_right);
            unbind();
        });
    }

    void check_consumer(const Type&, const DiscardUnit& unit) { check(unit.body); }

    void check_consumer(const Type&, const Branch& branch) {
        alternatives([&] { check(branch.on_true); }, [&] { check(branch.on_false); });
    }

    void check_consumer(const Type&, const Project& projection) { check(projection.result); }
    void check_consumer(const Type&, const Derelict& dereliction) { check(dereliction.result); }

public:
    Checker(const Program& program, TypeOracle* oracle) : program_(program), oracle_(oracle) {}

    bool run() {
        require(program_.discipline == Discipline::classical || structured(), "invalid calculus discipline");
        check_type(program_.result);
        check(program_.entry);
        return restricted_;
    }
};

} // namespace

void verify(const Program& program, TypeOracle* oracle) { Checker(program, oracle).run(); }

namespace {

struct Environment;
struct Continuation;
struct Cell;

struct ProducerClosure { const ProducerNode* term; const Environment* environment; };
struct ConsumerClosure { const ConsumerNode* term; const Environment* environment; };
struct CommandClosure { const CommandNode* term; const Environment* environment; };

struct FunctionValue { const Lambda* term; const Environment* environment; };
struct ProductValue { Cell* left; Cell* right; };
struct SumValue { Side side; Cell* payload; };
struct WithValue { const With* term; const Environment* environment; };
struct BangValue { ProducerClosure body; };
using ValueForm = std::variant<std::uint32_t, FunctionValue, Unit, ProductValue, SumValue, WithValue, BangValue>;
struct Value { const Type* type; ValueForm form; };

struct Busy {};
struct Cell {
    const Type* type;
    std::variant<ProducerClosure, Value, Busy> contents;
};

struct Environment {
    const std::string* name;
    std::variant<Cell*, const Continuation*> binding;
    const Environment* parent;
};

struct FunctionArgument { FunctionValue function; const Continuation* result; };
struct PairLeft { ProducerClosure pair; const Continuation* result; };
struct PairRight { const Type* type; Cell* left; const Continuation* result; };
struct InjectionPayload { const Type* type; Side side; const Continuation* result; };
struct PrimitiveArgument {
    ProducerClosure primitive;
    const Operation* operation;
    const Continuation* result;
    std::array<std::uint32_t, 2> operands{};
    std::size_t next = 0;
};
struct Update { Cell* cell; const Continuation* result; };

using ContinuationForm = std::variant<ConsumerClosure, FunctionArgument, PairLeft, PairRight,
                                      InjectionPayload, PrimitiveArgument, Update>;
struct Continuation { const Type* type; ContinuationForm form; };

struct Evaluate { ProducerClosure producer; const Continuation* consumer; };
struct Deliver { Value value; const Continuation* consumer; };
using State = std::variant<CommandClosure, Evaluate, Deliver, Result>;

template<class B>
B lookup(const Environment* environment, const std::string& name) {
    for (auto scope = environment; scope; scope = scope->parent) {
        if (*scope->name == name)
            if (const auto* binding = std::get_if<B>(&scope->binding)) return *binding;
    }
    throw Error("missing verified calculus binding: " + name);
}

} // namespace

struct Machine::Impl {
    const Program program;
    const Strategy strategy;
    State state;
    Statistics statistics;
    // Closures and frames point to stable arena entries and immutable source nodes.
    std::deque<Environment> environments;
    std::deque<Continuation> continuations;
    std::deque<Cell> cells;

    Impl(Program program, Strategy strategy, TypeOracle* oracle)
        : program(std::move(program)), strategy(strategy),
          state(CommandClosure{this->program.entry.get(), nullptr}) {
        require(strategy == Strategy::call_by_value || strategy == Strategy::call_by_name ||
                strategy == Strategy::call_by_need, "invalid calculus evaluation strategy");
        auto restricted = Checker(this->program, oracle).run();
        require(!restricted || strict(), "qualified or linear logical calculus types require call-by-value");
        require(!need() || this->program.discipline == Discipline::structured,
                "call-by-need requires the structured calculus discipline");
    }

    bool strict() const { return strategy == Strategy::call_by_value; }
    bool need() const { return strategy == Strategy::call_by_need; }

    template<class B>
    const Environment* extend(const Environment* environment, const std::string& name, B binding) {
        environments.push_back({&name, binding, environment});
        return &environments.back();
    }

    const Continuation* frame(const Type* type, ContinuationForm form) {
        continuations.push_back({type, std::move(form)});
        return &continuations.back();
    }

    const Continuation* close(ConsumerClosure consumer) {
        if (const auto* variable = std::get_if<Covariable>(&consumer.term->form))
            return lookup<const Continuation*>(consumer.environment, variable->name);
        return frame(&consumer.term->type, consumer);
    }

    Cell* suspend(ProducerClosure closure) {
        cells.push_back({&closure.term->type, closure});
        return &cells.back();
    }

    Cell* ready(Value value) {
        cells.push_back({value.type, value});
        return &cells.back();
    }

    void enter(const Command& command, const Environment* environment) {
        state = CommandClosure{command.get(), environment};
    }

    void evaluate(ProducerClosure producer, const Continuation* consumer) {
        match(producer.term->type, *consumer->type);
        state = Evaluate{producer, consumer};
    }

    void deliver(Value value, const Continuation* consumer) {
        match(*value.type, *consumer->type);
        state = Deliver{value, consumer};
    }

    void transition(CommandClosure command) {
        auto continuation = close({command.term->consumer.get(), command.environment});
        evaluate({command.term->producer.get(), command.environment}, continuation);
    }

    void transition(Evaluate next) {
        if (!strict()) {
            if (auto* source = std::get_if<ConsumerClosure>(&next.consumer->form)) {
                if (auto* binding = std::get_if<MuTilde>(&source->term->form)) {
                    enter(binding->body, extend(source->environment, binding->parameter.name,
                                               suspend(next.producer)));
                    return;
                }
            }
        }
        std::visit([&](const auto& form) { produce(next, form); }, next.producer.term->form);
    }

    void transition(Deliver next) {
        std::visit([&](const auto& form) { consume(next.value, form); }, next.consumer->form);
    }

    void transition(const Result&) {}

    void produce(Evaluate next, const Variable& variable) {
        auto* cell = lookup<Cell*>(next.producer.environment, variable.name);
        match(*cell->type, next.producer.term->type);
        if (const auto* value = std::get_if<Value>(&cell->contents)) {
            if (need()) ++statistics.memo_hits;
            deliver(*value, next.consumer);
            return;
        }
        const auto* suspended = std::get_if<ProducerClosure>(&cell->contents);
        require(bool(suspended), "re-entered a calculus thunk during demand");
        ++statistics.thunk_evaluations;
        if (need()) {
            auto closure = *suspended;
            auto update = frame(cell->type, Update{cell, next.consumer});
            evaluate(closure, update);
            cell->contents = Busy{};
        } else {
            evaluate(*suspended, next.consumer);
        }
    }

    void produce(Evaluate next, const Literal& literal) {
        deliver({&next.producer.term->type, literal.number}, next.consumer);
    }

    void produce(Evaluate next, const Lambda& lambda) {
        deliver({&next.producer.term->type, FunctionValue{&lambda, next.producer.environment}},
                next.consumer);
    }

    void produce(Evaluate next, const Mu& mu) {
        enter(mu.body, extend(next.producer.environment, mu.continuation.name, next.consumer));
    }

    void produce(Evaluate next, const Unit& unit) {
        deliver({&next.producer.term->type, unit}, next.consumer);
    }

    void produce(Evaluate next, const Pair& pair) {
        auto environment = next.producer.environment;
        if (strict()) {
            auto left = frame(&pair.left->type, PairLeft{next.producer, next.consumer});
            evaluate({pair.left.get(), environment}, left);
        } else {
            ProductValue value{suspend({pair.left.get(), environment}),
                               suspend({pair.right.get(), environment})};
            deliver({&next.producer.term->type, value}, next.consumer);
        }
    }

    void produce(Evaluate next, const Injection& injection) {
        ProducerClosure payload{injection.payload.get(), next.producer.environment};
        auto type = &next.producer.term->type;
        if (strict()) {
            auto continuation = frame(&payload.term->type,
                                      InjectionPayload{type, injection.side, next.consumer});
            evaluate(payload, continuation);
        } else {
            deliver({type, SumValue{injection.side, suspend(payload)}}, next.consumer);
        }
    }

    void produce(Evaluate next, const With& choice) {
        deliver({&next.producer.term->type, WithValue{&choice, next.producer.environment}},
                next.consumer);
    }

    void produce(Evaluate next, const Promote& promotion) {
        ProducerClosure body{promotion.body.get(), next.producer.environment};
        deliver({&next.producer.term->type, BangValue{body}}, next.consumer);
    }

    void produce(Evaluate next, const Primitive& primitive) {
        auto& operand = primitive.operands.front();
        auto continuation = frame(&operand->type,
                                  PrimitiveArgument{next.producer, &operation(primitive.operation),
                                                    next.consumer});
        evaluate({operand.get(), next.producer.environment}, continuation);
    }

    void consume(Value value, ConsumerClosure consumer) {
        std::visit([&](const auto& form) { eliminate(value, consumer.environment, form); },
                   consumer.term->form);
    }

    void consume(Value argument, const FunctionArgument& frame) {
        call(frame.function, ready(argument), frame.result);
    }

    void consume(Value left, const PairLeft& frame) {
        const auto& pair = std::get<Pair>(frame.pair.term->form);
        auto result = this->frame(&pair.right->type,
                                  PairRight{&frame.pair.term->type, ready(left), frame.result});
        evaluate({pair.right.get(), frame.pair.environment}, result);
    }

    void consume(Value right, const PairRight& frame) {
        deliver({frame.type, ProductValue{frame.left, ready(right)}}, frame.result);
    }

    void consume(Value payload, const InjectionPayload& frame) {
        deliver({frame.type, SumValue{frame.side, ready(payload)}}, frame.result);
    }

    void consume(Value value, PrimitiveArgument frame) {
        frame.operands[frame.next++] = std::get<std::uint32_t>(value.form);
        if (frame.next == frame.operation->arity) {
            auto result = calculate(frame.operation->code, frame.operands[0], frame.operands[1]);
            deliver({&frame.primitive.term->type, result}, frame.result);
        } else {
            const auto& primitive = std::get<Primitive>(frame.primitive.term->form);
            const auto& next = primitive.operands[frame.next];
            evaluate({next.get(), frame.primitive.environment}, this->frame(&next->type, frame));
        }
    }

    void consume(Value value, const Update& update) {
        require(std::holds_alternative<Busy>(update.cell->contents), "invalid calculus thunk update");
        match(*value.type, *update.cell->type);
        update.cell->contents = value;
        deliver(value, update.result);
    }

    void eliminate(Value value, const Environment*, const Halt&) {
        match(*value.type, program.result);
        Result result{*value.type, std::nullopt, std::nullopt};
        if (const auto* scalar = std::get_if<std::uint32_t>(&value.form)) result.scalar = *scalar;
        if (const auto* sum = std::get_if<SumValue>(&value.form)) result.injection = sum->side;
        state = std::move(result);
    }

    void eliminate(Value, const Environment*, const Covariable&) {
        throw Error("unresolved calculus continuation");
    }

    void call(FunctionValue function, Cell* argument, const Continuation* result) {
        match(*argument->type, function.term->parameter.type);
        auto environment = extend(function.environment, function.term->parameter.name, argument);
        evaluate({function.term->body.get(), environment}, result);
    }

    void eliminate(Value value, const Environment* environment, const Apply& apply) {
        auto function = std::get<FunctionValue>(value.form);
        auto result = close({apply.result.get(), environment});
        ProducerClosure argument{apply.argument.get(), environment};
        if (strict()) {
            evaluate(argument, frame(&argument.term->type, FunctionArgument{function, result}));
        } else {
            call(function, suspend(argument), result);
        }
    }

    void eliminate(Value value, const Environment* environment, const MuTilde& binding) {
        enter(binding.body, extend(environment, binding.parameter.name, ready(value)));
    }

    void eliminate(Value value, const Environment* environment, const Split& split) {
        auto pair = std::get<ProductValue>(value.form);
        environment = extend(environment, split.left.name, pair.left);
        enter(split.body, extend(environment, split.right.name, pair.right));
    }

    void eliminate(Value value, const Environment* environment, const Cases& cases) {
        auto sum = std::get<SumValue>(value.form);
        if (sum.side == Side::left)
            enter(cases.on_left, extend(environment, cases.left.name, sum.payload));
        else
            enter(cases.on_right, extend(environment, cases.right.name, sum.payload));
    }

    void eliminate(Value, const Environment* environment, const DiscardUnit& unit) {
        enter(unit.body, environment);
    }

    void eliminate(Value value, const Environment* environment, const Branch& branch) {
        enter(std::get<std::uint32_t>(value.form) ? branch.on_true : branch.on_false, environment);
    }

    void eliminate(Value value, const Environment* environment, const Project& projection) {
        auto choice = std::get<WithValue>(value.form);
        const auto& selected = projection.side == Side::left ? choice.term->left : choice.term->right;
        evaluate({selected.get(), choice.environment}, close({projection.result.get(), environment}));
    }

    void eliminate(Value value, const Environment* environment, const Derelict& dereliction) {
        // Evaluating on each elimination allows independently produced linear payloads.
        evaluate(std::get<BangValue>(value.form).body, close({dereliction.result.get(), environment}));
    }

    bool step() {
        if (std::holds_alternative<Result>(state)) return false;
        std::visit([&](auto focus) { transition(focus); }, state);
        ++statistics.steps;
        return true;
    }
};

Machine::Machine(Program program, Strategy strategy, TypeOracle* oracle)
    : impl_(std::make_unique<Impl>(std::move(program), strategy, oracle)) {}
Machine::~Machine() = default;
Machine::Machine(Machine&&) noexcept = default;
Machine& Machine::operator=(Machine&&) noexcept = default;
bool Machine::step() { return impl_->step(); }
bool Machine::halted() const { return std::holds_alternative<Result>(impl_->state); }

const Result& Machine::result() const {
    require(halted(), "calculus machine has not halted");
    return std::get<Result>(impl_->state);
}

const Statistics& Machine::statistics() const { return impl_->statistics; }

std::optional<Type> Machine::current_cut_type() const {
    if (auto* command = std::get_if<CommandClosure>(&impl_->state)) return command->term->producer->type;
    if (auto* evaluate = std::get_if<Evaluate>(&impl_->state)) return *evaluate->consumer->type;
    if (auto* deliver = std::get_if<Deliver>(&impl_->state)) return *deliver->consumer->type;
    return std::nullopt;
}

Result evaluate(const Program& program, Strategy strategy, std::size_t fuel, TypeOracle* oracle) {
    Machine machine(program, strategy, oracle);
    while (!machine.halted()) {
        require(fuel != 0, "calculus evaluation fuel exhausted");
        --fuel;
        machine.step();
    }
    return machine.result();
}

} // namespace sequentir::calculus
