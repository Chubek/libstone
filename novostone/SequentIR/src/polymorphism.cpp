#include "sequentir/polymorphism.hpp"

#include <functional>
#include <optional>
#include <utility>
#include <variant>

namespace sequentir::polymorphism {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw Error(message);
}

class Budget {
    std::size_t depth_ = 0;
    std::size_t remaining_;

public:
    explicit Budget(std::size_t visits = 1000000) : remaining_(visits) {}
    class Visit {
        Budget& budget_;
    public:
        explicit Visit(Budget& budget) : budget_(budget) {
            require(budget_.depth_ < 512, "polymorphism traversal depth exceeds 512");
            require(budget_.remaining_ != 0, "polymorphism traversal budget exhausted");
            ++budget_.depth_;
            --budget_.remaining_;
        }
        Visit(const Visit&) = delete;
        Visit& operator=(const Visit&) = delete;
        ~Visit() { --budget_.depth_; }
    };
};

using Kind = Type::Kind;
bool quantified(Kind kind) { return kind == Kind::forall || kind == Kind::exists; }
bool binary(Kind kind) { return kind == Kind::arrow || kind == Kind::product || kind == Kind::sum; }

Type make_binary(Kind kind, Type left, Type right) {
    switch (kind) {
    case Kind::arrow: return Type::arrow(std::move(left), std::move(right));
    case Kind::product: return Type::product(std::move(left), std::move(right));
    case Kind::sum: return Type::sum(std::move(left), std::move(right));
    default: throw Error("not a binary polymorphism type");
    }
}

Type make_quantified(Kind kind, std::string name, Type body) {
    if (kind == Kind::forall) return Type::forall(std::move(name), std::move(body));
    return Type::exists(std::move(name), std::move(body));
}

template<class T>
const T* lookup(const std::vector<std::pair<std::string, T>>& scope, const std::string& name) {
    for (auto local = scope.rbegin(); local != scope.rend(); ++local)
        if (local->first == name) return &local->second;
    return nullptr;
}

using Names = std::vector<std::pair<std::string, std::string>>;

void collect_names(const Type& type, Names& bound, std::set<std::string>& names,
                   bool free_only, Budget& budget) {
    Budget::Visit visit(budget);
    auto kind = type.kind();
    if (kind == Kind::variable) {
        if (!free_only || !lookup(bound, type.name())) names.insert(type.name());
    } else if (quantified(kind)) {
        if (!free_only) names.insert(type.name());
        bound.emplace_back(type.name(), std::string{});
        collect_names(type.first(), bound, names, free_only, budget);
        bound.pop_back();
    } else if (binary(kind)) {
        collect_names(type.first(), bound, names, free_only, budget);
        collect_names(type.second(), bound, names, free_only, budget);
    }
}

std::set<std::string> free_names(const Type& type, Budget& budget) {
    std::set<std::string> names;
    Names binders;
    collect_names(type, binders, names, true, budget);
    return names;
}

Type replace(const Type& type, const std::string& name, const Type& replacement,
             const std::set<std::string>& free, std::set<std::string>& taken,
             Names& binders, std::size_t& supply, Budget& budget) {
    Budget::Visit visit(budget);
    auto kind = type.kind();
    if (kind == Kind::variable) {
        if (auto bound = lookup(binders, type.name())) return Type::variable(*bound);
        return type.name() == name ? replacement : type;
    }
    if (quantified(kind)) {
        auto binder = type.name();
        if (binder != name && !lookup(binders, name) && free.count(binder)) {
            do {
                binder = type.name() + "$" + std::to_string(supply++);
            } while (!taken.insert(binder).second);
        }
        binders.emplace_back(type.name(), binder);
        auto body = replace(type.first(), name, replacement, free, taken, binders, supply, budget);
        binders.pop_back();
        return make_quantified(kind, std::move(binder), std::move(body));
    }
    if (binary(kind)) {
        auto left = replace(type.first(), name, replacement, free, taken, binders, supply, budget);
        auto right = replace(type.second(), name, replacement, free, taken, binders, supply, budget);
        return make_binary(kind, std::move(left), std::move(right));
    }
    return type;
}

Type substitute_type(const Type& type, const std::string& name, const Type& replacement,
                     Budget& budget) {
    require(!name.empty(), "empty polymorphism substitution variable");
    if (!free_names(type, budget).count(name)) return type;
    auto free = free_names(replacement, budget);
    auto taken = free;
    Names binders;
    collect_names(type, binders, taken, false, budget);
    std::size_t supply = 0;
    return replace(type, name, replacement, free, taken, binders, supply, budget);
}

Type open_quantifier(const Type& type, const Type& argument, Budget& budget) {
    require(quantified(type.kind()), "polymorphism instantiation requires a quantified type");
    return substitute_type(type.first(), type.name(), argument, budget);
}

using Levels = std::vector<std::pair<std::string, std::size_t>>;

bool equivalent(const Type& left, const Type& right, Levels& left_binders, Levels& right_binders,
                Budget& budget) {
    Budget::Visit visit(budget);
    auto kind = left.kind();
    if (kind != right.kind()) return false;
    if (kind == Kind::scalar) return left.scalar() == right.scalar();
    if (kind == Kind::variable) {
        auto a = lookup(left_binders, left.name());
        auto b = lookup(right_binders, right.name());
        return a && b ? *a == *b : !a && !b && left.name() == right.name();
    }
    if (binary(kind)) {
        return equivalent(left.first(), right.first(), left_binders, right_binders, budget) &&
               equivalent(left.second(), right.second(), left_binders, right_binders, budget);
    }
    if (quantified(kind)) {
        left_binders.emplace_back(left.name(), left_binders.size());
        right_binders.emplace_back(right.name(), right_binders.size());
        auto equal = equivalent(left.first(), right.first(), left_binders, right_binders, budget);
        left_binders.pop_back();
        right_binders.pop_back();
        return equal;
    }
    return true;
}

bool alpha_equal(const Type& left, const Type& right, Budget& budget) {
    Levels left_binders, right_binders;
    return equivalent(left, right, left_binders, right_binders, budget);
}

std::string print_type(const Type& type, Budget& budget) {
    Budget::Visit visit(budget);
    auto component = [&](const Type& part) { return print_type(part, budget); };
    switch (type.kind()) {
    case Kind::scalar: return type.scalar().str();
    case Kind::unit: return "1";
    case Kind::variable: return type.name();
    case Kind::arrow: return "(" + component(type.first()) + " -> " + component(type.second()) + ")";
    case Kind::product: return "(" + component(type.first()) + " * " + component(type.second()) + ")";
    case Kind::sum: return "(" + component(type.first()) + " + " + component(type.second()) + ")";
    case Kind::forall: return "(forall " + type.name() + ". " + component(type.first()) + ")";
    case Kind::exists: return "(exists " + type.name() + ". " + component(type.first()) + ")";
    }
    throw Error("invalid polymorphism type");
}

} // namespace

struct Type::Node {
    Kind kind;
    std::string name;
    std::vector<Type> parts;
    std::optional<sequentir::Type> scalar;
};

Type::Type() : Type(sequentir::Type{}) {}
Type::Type(sequentir::Type scalar)
    : Type(Node{Kind::scalar, {}, {}, std::move(scalar)}) {
    require(this->scalar().usage == Usage::unrestricted,
            "polymorphism requires unrestricted scalar types");
    (void)calculus::Type(this->scalar());
}
Type::Type(Node node) : node_(std::make_shared<const Node>(std::move(node))) {}

const Type::Node& Type::node() const {
    require(bool(node_), "missing polymorphism type");
    return *node_;
}

Type Type::unit() { return Type(Node{Kind::unit, {}, {}, {}}); }
Type Type::variable(std::string name) {
    require(!name.empty(), "empty polymorphism type variable");
    return Type(Node{Kind::variable, std::move(name), {}, {}});
}
Type Type::arrow(Type left, Type right) {
    return Type(Node{Kind::arrow, {}, {std::move(left), std::move(right)}, {}});
}
Type Type::product(Type left, Type right) {
    return Type(Node{Kind::product, {}, {std::move(left), std::move(right)}, {}});
}
Type Type::sum(Type left, Type right) {
    return Type(Node{Kind::sum, {}, {std::move(left), std::move(right)}, {}});
}
Type Type::forall(std::string name, Type body) {
    require(!name.empty(), "empty universal type binder");
    return Type(Node{Kind::forall, std::move(name), {std::move(body)}, {}});
}
Type Type::exists(std::string name, Type body) {
    require(!name.empty(), "empty existential type binder");
    return Type(Node{Kind::exists, std::move(name), {std::move(body)}, {}});
}

Type::Kind Type::kind() const { return node().kind; }
const sequentir::Type& Type::scalar() const {
    require(kind() == Kind::scalar, "polymorphism type is not a scalar");
    return *node().scalar;
}
const std::string& Type::name() const {
    require(kind() == Kind::variable || quantified(kind()), "polymorphism type has no name");
    return node().name;
}
const Type& Type::first() const {
    require(!node().parts.empty(), "polymorphism type has no first component");
    return node().parts.front();
}
const Type& Type::second() const {
    require(node().parts.size() == 2, "polymorphism type has no second component");
    return node().parts[1];
}
std::string Type::str() const {
    Budget budget;
    return print_type(*this, budget);
}
bool Type::operator==(const Type& other) const {
    Budget budget;
    return alpha_equal(*this, other, budget);
}

std::set<std::string> free_type_variables(const Type& type) {
    Budget budget;
    return free_names(type, budget);
}

Type substitute(const Type& type, const std::string& name, const Type& replacement) {
    Budget budget;
    return substitute_type(type, name, replacement, budget);
}

Type instantiate(const Type& type, const Type& argument) {
    Budget budget;
    return open_quantifier(type, argument, budget);
}

namespace {

struct Variable { std::string name; };
struct Word { std::uint32_t value; };
struct Boolean { bool value; };
struct Unit {};
struct Lambda { std::string parameter; Type domain; Term body; };
struct Apply { Term function, argument; };
struct Let { std::string name; Term value, body; };
struct Pair { Term left, right; };
struct Split { Term pair; std::string left, right; Term body; };
struct Injection { calculus::Side side; Term payload; Type other; };
struct Cases { Term sum; std::string left, right; Term on_left, on_right; };
struct Branch { Term condition, on_true, on_false; };
struct Primitive { std::string operation; std::vector<Term> operands; sequentir::Type result; };
struct TypeLambda { std::string parameter; Term body; };
struct TypeApply { Term function; Type argument; };
struct Pack { Type existential, witness; Term payload; };
struct Unpack { Term package; std::string hidden_type, payload; Term body; };

using Form = std::variant<Variable, Word, Boolean, Unit, Lambda, Apply, Let, Pair, Split, Injection,
                          Cases, Branch, Primitive, TypeLambda, TypeApply, Pack, Unpack>;

template <class... Functions>
struct Visitor : Functions... { using Functions::operator()...; };
template <class... Functions>
Visitor(Functions...) -> Visitor<Functions...>;

} // namespace

struct TermNode { Form form; };

namespace {
Term term(Form form) { return std::make_shared<const TermNode>(TermNode{std::move(form)}); }
} // namespace

Term variable(std::string name) { return term(Variable{std::move(name)}); }
Term u32(std::uint32_t value) { return term(Word{value}); }
Term boolean(bool value) { return term(Boolean{value}); }
Term unit() { return term(Unit{}); }
Term lambda(std::string parameter, Type domain, Term body) {
    return term(Lambda{std::move(parameter), std::move(domain), std::move(body)});
}
Term apply(Term function, Term argument) {
    return term(Apply{std::move(function), std::move(argument)});
}
Term let(std::string name, Term value, Term body) {
    return term(Let{std::move(name), std::move(value), std::move(body)});
}
Term pair(Term left, Term right) { return term(Pair{std::move(left), std::move(right)}); }
Term split(Term product, std::string left, std::string right, Term body) {
    return term(Split{std::move(product), std::move(left), std::move(right), std::move(body)});
}
Term inject_left(Term payload, Type right) {
    return term(Injection{calculus::Side::left, std::move(payload), std::move(right)});
}
Term inject_right(Type left, Term payload) {
    return term(Injection{calculus::Side::right, std::move(payload), std::move(left)});
}
Term cases(Term sum, std::string left, Term on_left, std::string right, Term on_right) {
    return term(Cases{std::move(sum), std::move(left), std::move(right),
                      std::move(on_left), std::move(on_right)});
}
Term branch(Term condition, Term on_true, Term on_false) {
    return term(Branch{std::move(condition), std::move(on_true), std::move(on_false)});
}
Term primitive(std::string operation, std::vector<Term> operands, sequentir::Type result) {
    return term(Primitive{std::move(operation), std::move(operands), std::move(result)});
}
Term type_lambda(std::string parameter, Term body) {
    return term(TypeLambda{std::move(parameter), std::move(body)});
}
Term type_apply(Term function, Type argument) {
    return term(TypeApply{std::move(function), std::move(argument)});
}
Term pack(Type existential, Type witness, Term payload) {
    return term(Pack{std::move(existential), std::move(witness), std::move(payload)});
}
Term unpack(Term package, std::string hidden_type, std::string payload, Term body) {
    return term(Unpack{std::move(package), std::move(hidden_type), std::move(payload), std::move(body)});
}

namespace {

const Type& bool_type() {
    static const Type type(sequentir::Type::parse("bool"));
    return type;
}

class Checker {
    Budget budget_;
    Names types_;
    std::vector<std::pair<std::string, Type>> values_;
    std::size_t fresh_ = 0;

    void match(const Type& actual, const Type& expected) {
        if (!alpha_equal(actual, expected, budget_)) {
            throw Error("polymorphism type mismatch: expected " + expected.str() + ", got " + actual.str());
        }
    }

    // Resolve each lexical type binder to a fresh rigid name. Types already in
    // the value environment keep their meaning under later type shadowing.
    std::string bind_type(const std::string& name) {
        require(!name.empty(), "empty polymorphism type binder");
        auto rigid = name + "$" + std::to_string(fresh_++);
        types_.emplace_back(name, rigid);
        return rigid;
    }

    Type resolve(const Type& type) {
        Budget::Visit visit(budget_);
        auto kind = type.kind();
        if (kind == Kind::variable) {
            auto bound = lookup(types_, type.name());
            if (!bound) throw Error("unbound polymorphism type variable: " + type.name());
            return Type::variable(*bound);
        }
        if (quantified(kind)) {
            auto name = bind_type(type.name());
            auto body = resolve(type.first());
            types_.pop_back();
            return make_quantified(kind, std::move(name), std::move(body));
        }
        if (binary(kind)) {
            auto left = resolve(type.first());
            auto right = resolve(type.second());
            return make_binary(kind, std::move(left), std::move(right));
        }
        return type;
    }

    void bind_value(const std::string& name, Type type) {
        require(!name.empty(), "empty polymorphism value binder");
        values_.emplace_back(name, std::move(type));
    }

    Type scoped(const std::string& name, Type type, const Term& body) {
        bind_value(name, std::move(type));
        auto result = infer(body);
        values_.pop_back();
        return result;
    }

    Type check_primitive(const Primitive& op) {
        Type result(op.result);
        std::vector<calculus::Producer> inputs;
        for (const auto& operand : op.operands) {
            auto type = infer(operand);
            require(type.kind() == Kind::scalar, "primitive operand must be a known scalar type");
            inputs.push_back(type.scalar().boolean() ? calculus::boolean(false) : calculus::u32(0));
        }
        // Ask the core verifier for the signature, including in abstraction
        // bodies and source branches that may disappear during elaboration.
        auto output = calculus::Type(op.result);
        auto expression = calculus::primitive(op.operation, std::move(inputs), op.result);
        calculus::verify({output, calculus::cut(std::move(expression), calculus::halt(output)),
                          calculus::Discipline::structured});
        return result;
    }

public:
    Type infer(const Term& expression) {
        Budget::Visit visit(budget_);
        require(bool(expression), "missing polymorphism term");
        return std::visit(Visitor{
            [&](const Variable& v) {
                auto bound = lookup(values_, v.name);
                if (!bound) throw Error("unbound polymorphism value: " + v.name);
                return *bound;
            },
            [](const Word&) { return Type(); },
            [](const Boolean&) { return bool_type(); },
            [](const Unit&) { return Type::unit(); },
            [&](const Lambda& fun) {
                auto domain = resolve(fun.domain);
                auto body = scoped(fun.parameter, domain, fun.body);
                return Type::arrow(std::move(domain), std::move(body));
            },
            [&](const Apply& app) {
                auto fn = infer(app.function);
                require(fn.kind() == Kind::arrow, "polymorphism value application requires a function");
                match(infer(app.argument), fn.first());
                return fn.second();
            },
            [&](const Let& let) { return scoped(let.name, infer(let.value), let.body); },
            [&](const Pair& pair) {
                auto left = infer(pair.left);
                auto right = infer(pair.right);
                return Type::product(std::move(left), std::move(right));
            },
            [&](const Split& split) {
                auto type = infer(split.pair);
                require(type.kind() == Kind::product, "polymorphism split requires a product");
                require(split.left != split.right, "duplicate polymorphism split binder");
                bind_value(split.left, type.first());
                auto result = scoped(split.right, type.second(), split.body);
                values_.pop_back();
                return result;
            },
            [&](const Injection& inj) {
                auto payload = infer(inj.payload);
                auto other = resolve(inj.other);
                return inj.side == calculus::Side::left ? Type::sum(payload, other) : Type::sum(other, payload);
            },
            [&](const Cases& cases) {
                auto type = infer(cases.sum);
                require(type.kind() == Kind::sum, "polymorphism cases requires a sum");
                auto left = scoped(cases.left, type.first(), cases.on_left);
                match(scoped(cases.right, type.second(), cases.on_right), left);
                return left;
            },
            [&](const Branch& branch) {
                match(infer(branch.condition), bool_type());
                auto on_true = infer(branch.on_true);
                match(infer(branch.on_false), on_true);
                return on_true;
            },
            [&](const Primitive& primitive) { return check_primitive(primitive); },
            [&](const TypeLambda& all) {
                auto rigid = bind_type(all.parameter);
                auto body = infer(all.body);
                types_.pop_back();
                return Type::forall(std::move(rigid), std::move(body));
            },
            [&](const TypeApply& app) {
                auto fn = infer(app.function);
                require(fn.kind() == Kind::forall, "type application requires a universal type");
                return open_quantifier(fn, resolve(app.argument), budget_);
            },
            [&](const Pack& pack) {
                auto type = resolve(pack.existential);
                require(type.kind() == Kind::exists, "pack requires an existential type");
                auto payload_type = open_quantifier(type, resolve(pack.witness), budget_);
                match(infer(pack.payload), payload_type);
                return type;
            },
            [&](const Unpack& unpack) {
                auto type = infer(unpack.package);
                require(type.kind() == Kind::exists, "unpack requires an existential package");
                auto hidden = bind_type(unpack.hidden_type);
                auto payload = open_quantifier(type, Type::variable(hidden), budget_);
                auto result = scoped(unpack.payload, std::move(payload), unpack.body);
                types_.pop_back();
                require(!free_names(result, budget_).count(hidden),
                        "existential type variable escapes unpack");
                return result;
            }
        }, expression->form);
    }
};

// The polymorphic layer has no runtime type reflection. Its elaborator reduces
// closures and constructor eliminations, retaining scalar work and conditionals
// as core commands. A residual conditional shares its checked result type but
// does not need a common core representation for polymorphic source values.
struct ValueNode;
struct BindingNode;
using Value = std::shared_ptr<const ValueNode>;
using Environment = std::shared_ptr<const BindingNode>;
struct BindingNode { std::string name; Value value; Environment outer; };
struct Function { std::string parameter; Term body; Environment environment; };
struct TypeFunction { Term body; Environment environment; };
struct Product { Value left, right; };
struct Sum { calculus::Side side; Value payload; };
struct Package { Value payload; };
struct ValueNode {
    std::variant<calculus::Producer, Unit, Function, TypeFunction, Product, Sum, Package> form;
};

template <class Form>
Value value(Form form) { return std::make_shared<const ValueNode>(ValueNode{std::move(form)}); }

Environment extend(const Environment& env, const std::string& name, const Value& bound) {
    return std::make_shared<const BindingNode>(BindingNode{name, bound, env});
}

Value lookup_value(const Environment& env, const std::string& name) {
    for (auto frame = env.get(); frame; frame = frame->outer.get())
        if (frame->name == name) return frame->value;
    throw Error("unbound value during polymorphism elaboration: " + name);
}

template <class Form>
const Form& form_of(const Value& result) {
    auto form = std::get_if<Form>(&result->form);
    require(bool(form), "unexpected value during polymorphism elaboration");
    return *form;
}

calculus::Type observation_type(const Type& source, Budget& budget) {
    Budget::Visit visit(budget);
    switch (source.kind()) {
    case Kind::scalar: return calculus::Type(source.scalar());
    case Kind::unit: return calculus::Type::unit();
    case Kind::product:
        return calculus::Type::product(observation_type(source.first(), budget),
                                       observation_type(source.second(), budget));
    case Kind::sum:
        return calculus::Type::sum(observation_type(source.first(), budget),
                                   observation_type(source.second(), budget));
    default: throw Error("polymorphism execution requires a first-order result type");
    }
}

class Elaborator {
    using Next = std::function<calculus::Command(const Value&)>;
    using Inputs = std::vector<calculus::Producer>;
    using NextInputs = std::function<calculus::Command(Inputs)>;

    Budget budget_{100000};
    std::size_t fresh_ = 0;

    calculus::Producer materialize(const Value& result, const calculus::Type& type) {
        Budget::Visit visit(budget_);
        switch (type.kind()) {
        case calculus::Type::Kind::scalar:
            return form_of<calculus::Producer>(result);
        case calculus::Type::Kind::unit:
            (void)form_of<Unit>(result);
            return calculus::unit();
        case calculus::Type::Kind::product: {
            const auto& product = form_of<Product>(result);
            auto left = materialize(product.left, type.first());
            auto right = materialize(product.right, type.second());
            return calculus::pair(std::move(left), std::move(right));
        }
        case calculus::Type::Kind::sum: {
            const auto& sum = form_of<Sum>(result);
            if (sum.side == calculus::Side::left)
                return calculus::inject_left(materialize(sum.payload, type.first()), type.second());
            return calculus::inject_right(type.first(), materialize(sum.payload, type.second()));
        }
        default: throw Error("unexpected result type during polymorphism elaboration");
        }
    }

    calculus::Command arguments(const std::vector<Term>& operands, const Environment& env,
                                const Inputs& inputs, const NextInputs& next) {
        auto index = inputs.size();
        if (index == operands.size()) return next(inputs);
        return lower(operands[index], env, [&](const Value& result) {
            auto collected = inputs;
            collected.push_back(form_of<calculus::Producer>(result));
            return arguments(operands, env, collected, next);
        });
    }

    calculus::Command lower(const Term& expression, const Environment& env, const Next& next) {
        Budget::Visit visit(budget_);
        return std::visit(Visitor{
            [&](const Variable& v) { return next(lookup_value(env, v.name)); },
            [&](const Word& word) { return next(value(calculus::u32(word.value))); },
            [&](const Boolean& b) { return next(value(calculus::boolean(b.value))); },
            [&](const Unit& unit) { return next(value(unit)); },
            [&](const Lambda& fun) { return next(value(Function{fun.parameter, fun.body, env})); },
            [&](const Apply& app) {
                return lower(app.function, env, [&](const Value& result) {
                    const auto& fn = form_of<Function>(result);
                    return lower(app.argument, env, [&](const Value& argument) {
                        return lower(fn.body, extend(fn.environment, fn.parameter, argument), next);
                    });
                });
            },
            [&](const Let& let) {
                return lower(let.value, env, [&](const Value& bound) {
                    return lower(let.body, extend(env, let.name, bound), next);
                });
            },
            [&](const Pair& pair) {
                return lower(pair.left, env, [&](const Value& left) {
                    return lower(pair.right, env, [&](const Value& right) {
                        return next(value(Product{left, right}));
                    });
                });
            },
            [&](const Split& split) {
                return lower(split.pair, env, [&](const Value& result) {
                    const auto& product = form_of<Product>(result);
                    auto bound = extend(extend(env, split.left, product.left), split.right, product.right);
                    return lower(split.body, bound, next);
                });
            },
            [&](const Injection& inj) {
                return lower(inj.payload, env, [&](const Value& payload) {
                    return next(value(Sum{inj.side, payload}));
                });
            },
            [&](const Cases& cases) {
                return lower(cases.sum, env, [&](const Value& result) {
                    const auto& sum = form_of<Sum>(result);
                    if (sum.side == calculus::Side::left)
                        return lower(cases.on_left, extend(env, cases.left, sum.payload), next);
                    return lower(cases.on_right, extend(env, cases.right, sum.payload), next);
                });
            },
            [&](const Branch& branch) {
                return lower(branch.condition, env, [&](const Value& condition) {
                    auto on_true = lower(branch.on_true, env, next);
                    auto on_false = lower(branch.on_false, env, next);
                    return calculus::cut(form_of<calculus::Producer>(condition),
                                         calculus::branch(std::move(on_true), std::move(on_false)));
                });
            },
            [&](const Primitive& op) {
                return arguments(op.operands, env, {}, [&](Inputs operands) {
                    calculus::Binding binding{"$poly" + std::to_string(fresh_++), calculus::Type(op.result)};
                    auto body = next(value(calculus::variable(binding)));
                    return calculus::cut(calculus::primitive(op.operation, std::move(operands), op.result),
                                         calculus::mu_tilde(std::move(binding), std::move(body)));
                });
            },
            [&](const TypeLambda& all) { return next(value(TypeFunction{all.body, env})); },
            [&](const TypeApply& app) {
                return lower(app.function, env, [&](const Value& result) {
                    const auto& fn = form_of<TypeFunction>(result);
                    return lower(fn.body, fn.environment, next);
                });
            },
            [&](const Pack& pack) {
                return lower(pack.payload, env, [&](const Value& payload) {
                    return next(value(Package{payload}));
                });
            },
            [&](const Unpack& unpack) {
                return lower(unpack.package, env, [&](const Value& result) {
                    return lower(unpack.body, extend(env, unpack.payload, form_of<Package>(result).payload), next);
                });
            }
        }, expression->form);
    }

public:
    calculus::Program program(const Term& term, const Type& type) {
        auto result = observation_type(type, budget_);
        auto entry = lower(term, {}, [&](const Value& answer) {
            return calculus::cut(materialize(answer, result), calculus::halt(result));
        });
        return {std::move(result), std::move(entry), calculus::Discipline::structured};
    }
};

calculus::Program build(const Term& term) {
    return Elaborator{}.program(term, check(term));
}

} // namespace

Type check(const Term& term) { return Checker{}.infer(term); }

calculus::Program elaborate(const Term& term) {
    auto program = build(term);
    calculus::verify(program);
    return program;
}

calculus::Result evaluate(const Term& term, std::size_t fuel, TypeOracle* scalar_oracle) {
    return calculus::evaluate(build(term), calculus::Strategy::call_by_value, fuel, scalar_oracle);
}

} // namespace sequentir::polymorphism
