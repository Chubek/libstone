#include "sequentir/polymorphism.hpp"

#include <iostream>
#include <string_view>

namespace {

namespace core = sequentir::calculus;
using namespace sequentir::polymorphism;
using sequentir::Error;

const Type word;
const Type truth(sequentir::Type::parse("bool"));

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template <class Test>
void rejects(Test test, std::string_view expected) {
    try {
        test();
    } catch (const Error& error) {
        if (std::string_view(error.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected rejection: " + std::string(expected));
}

Term add(Term left, Term right) { return primitive("add", {left, right}, word.scalar()); }
Term equal(Term left, Term right) { return primitive("eq", {left, right}, truth.scalar()); }

Term identity() {
    return type_lambda("T", lambda("x", Type::variable("T"), variable("x")));
}

Type identity_type() {
    auto parameter = Type::variable("T");
    return Type::forall("T", Type::arrow(parameter, parameter));
}

void type_operations() {
    const auto a = Type::variable("A");
    const auto b = Type::variable("B");
    const auto c = Type::variable("C");
    auto universal = Type::forall("A", Type::forall("B", Type::arrow(a, b)));
    auto opened = instantiate(universal, b);
    auto expected = Type::forall("C", Type::arrow(b, c));
    expect(opened == expected && free_type_variables(opened) == std::set<std::string>{"B"},
           "substitution captured an open type argument");
    expect(opened != Type::forall("B", Type::arrow(b, b)), "bound and free occurrences compared equal");
    expect(expected != Type::exists("C", Type::arrow(b, c)), "quantifier kinds compared equal");
    expect(Type::forall("A", Type::forall("A", a)) == Type::forall("B", Type::forall("C", c)),
           "alpha equivalence ignored innermost binder");
    expect(Type::forall("A", Type::forall("A", a)) != Type::forall("B", Type::forall("C", b)),
           "alpha equivalence confused inner and outer binders");

    auto mixed = Type::product(a, Type::exists("A", a));
    expect(substitute(mixed, "A", b) == Type::product(b, Type::exists("C", c)),
           "substitution passed through a shadowing existential");
    auto reserved = Type::variable("B$0");
    auto tricky = Type::forall("B", Type::product(a, reserved));
    expect(free_type_variables(substitute(tricky, "A", b)) == std::set<std::string>{"B", "B$0"},
           "freshening captured an existing generated-looking name");
    rejects([&] { instantiate(a, b); }, "quantified type");
}

void universal_values() {
    auto id = identity();
    expect(check(id) == identity_type(), "identity did not retain a universally quantified type");
    auto use_twice = let("id", id,
        branch(apply(type_apply(variable("id"), truth), boolean(true)),
               apply(type_apply(variable("id"), word), u32(42)), u32(0)));
    auto program = elaborate(use_twice);
    expect(program.discipline == core::Discipline::structured, "wrong elaboration discipline");
    core::verify(program);
    expect(core::evaluate(program, core::Strategy::call_by_value).scalar == 42,
           "one binding could not be instantiated at both bool and u32");
    expect(evaluate(use_twice).type == core::Type(), "observation had the wrong scalar type");
    rejects([&] { evaluate(use_twice, 0); }, "fuel exhausted");

    auto id_type = identity_type();
    auto impredicative = let("id", id,
        apply(type_apply(apply(type_apply(variable("id"), id_type), variable("id")), word), u32(36)));
    expect(evaluate(impredicative).scalar == 36, "quantified type argument did not execute");

    auto higher_rank = lambda("f", id_type,
        branch(apply(type_apply(variable("f"), truth), boolean(false)), u32(0),
               apply(type_apply(variable("f"), word), u32(71))));
    expect(evaluate(apply(higher_rank, id)).scalar == 71, "higher-rank parameter did not execute");
}

void shadowing() {
    auto a = Type::variable("A");
    auto b = Type::variable("B");
    auto shadow_type = type_lambda("A", lambda("outer", a,
        type_lambda("A", lambda("inner", a, variable("outer")))));
    auto expected = Type::forall("A", Type::arrow(a, Type::forall("B", Type::arrow(b, a))));
    expect(check(shadow_type) == expected, "type binder captured an outer value annotation");
    auto call = apply(type_apply(apply(type_apply(shadow_type, word), u32(19)), truth), boolean(false));
    expect(evaluate(call).scalar == 19, "type abstraction lost its lexical value environment");

    auto open_argument = type_lambda("B",
        type_apply(type_lambda("A", type_lambda("B", lambda("x", a, variable("x")))), b));
    expect(check(open_argument) == Type::forall("B", Type::forall("A", Type::arrow(b, b))),
           "type application captured a lexically scoped argument");
    auto word_call = apply(type_apply(type_apply(open_argument, word), truth), u32(52));
    expect(evaluate(word_call).scalar == 52, "open type argument did not execute");

    auto capture = let("x", u32(12), let("f", type_lambda("x", variable("x")),
        let("x", boolean(false), type_apply(variable("f"), truth))));
    expect(evaluate(capture).scalar == 12, "value and type namespaces or lexical closure were confused");
}

Type abstract_interface() {
    auto t = Type::variable("T");
    return Type::exists("T", Type::product(t, Type::arrow(t, word)));
}

Term abstract_value() {
    return pack(abstract_interface(), word, pair(u32(40), lambda("n", word, add(variable("n"), u32(2)))));
}

void existentials() {
    auto use_interface = [](Term package) {
        return unpack(package, "Hidden", "payload",
            split(variable("payload"), "data", "interpret", apply(variable("interpret"), variable("data"))));
    };
    auto alternate = pack(abstract_interface(), truth,
        pair(boolean(true), lambda("b", truth, branch(variable("b"), u32(7), u32(6)))));
    auto select = branch(equal(u32(2), u32(3)), abstract_value(), alternate);
    expect(evaluate(use_interface(select)).scalar == 7, "dynamic package selection lost the hidden witness");
    expect(evaluate(use_interface(abstract_value())).scalar == 42, "package interface did not execute");
    auto closed_method = unpack(select, "T", "payload", split(variable("payload"), "data", "interpret",
        lambda("unit", Type::unit(), apply(variable("interpret"), variable("data")))));
    expect(evaluate(apply(closed_method, unit())).scalar == 7,
           "witness-independent closure did not retain the hidden payload");

    auto t = Type::variable("T");
    auto opaque = Type::exists("T", t);
    auto package = pack(opaque, word, u32(4));
    auto repack = unpack(package, "T", "hidden", pack(opaque, t, variable("hidden")));
    expect(check(repack) == opaque, "a witness could not be repackaged abstractly");
    auto outer = type_lambda("T", lambda("x", t, unpack(package, "T", "value", variable("x"))));
    expect(check(outer) == Type::forall("T", Type::arrow(t, t)),
           "escape check confused the unpack binder with an outer binder of the same name");
    auto unpacked = unpack(repack, "T", "opaque", u32(5));
    expect(evaluate(unpacked).scalar == 5, "repackaged witness could not be opened");

    rejects([&] { check(unpack(package, "T", "value", variable("value"))); }, "escapes unpack");
    rejects([&] { check(unpack(package, "T", "value", lambda("u", Type::unit(), variable("value")))); },
            "escapes unpack");
    rejects([&] { check(unpack(package, "T", "value", add(variable("value"), u32(1)))); }, "known scalar");
    rejects([&] { check(pack(opaque, truth, u32(3))); }, "type mismatch");
    rejects([&] { check(unpack(u32(3), "T", "value", unit())); }, "existential package");
    rejects([&] { elaborate(package); }, "first-order result");
}

void algebraic_data() {
    auto t = Type::variable("T");
    auto make = type_lambda("T", lambda("value", t, inject_left(variable("value"), Type::unit())));
    auto alternative = branch(equal(u32(0), u32(1)),
        apply(type_apply(make, word), u32(11)), inject_right(word, unit()));
    auto result = evaluate(alternative);
    expect(result.injection == core::Side::right &&
           result.type == core::Type::sum(core::Type(), core::Type::unit()), "wrong residual sum");
    auto inspect = cases(alternative, "word", variable("word"), "unit", u32(31));
    expect(evaluate(inspect).scalar == 31, "sum elimination returned the wrong branch");
    auto product = evaluate(pair(unit(), alternative));
    expect(product.type == core::Type::product(core::Type::unit(), result.type), "wrong residual product");
}

void church_list() {
    // List u32 = forall R. (u32 -> R -> R) -> R -> R.
    auto r = Type::variable("R");
    auto step = Type::arrow(word, Type::arrow(r, r));
    auto list = Type::forall("R", Type::arrow(step, Type::arrow(r, r)));
    auto empty = type_lambda("R", lambda("step", step, lambda("end", r, variable("end"))));
    auto push = lambda("head", word, lambda("tail", list, type_lambda("R",
        lambda("step", step, lambda("end", r,
            apply(apply(variable("step"), variable("head")),
                  apply(apply(type_apply(variable("tail"), r), variable("step")), variable("end"))))))));
    auto two = let("push", push, let("empty", empty,
        apply(apply(variable("push"), u32(12)),
              apply(apply(variable("push"), u32(30)), variable("empty")))));
    auto sum = lambda("head", word, lambda("tail", word, add(variable("head"), variable("tail"))));
    auto any = lambda("head", word, lambda("tail", truth,
        branch(equal(variable("head"), u32(30)), boolean(true), variable("tail"))));
    expect(check(two) == list, "Church encoding did not retain the polymorphic fold");
    auto observation = let("list", two,
        branch(apply(apply(type_apply(variable("list"), truth), any), boolean(false)),
               apply(apply(type_apply(variable("list"), word), sum), u32(0)), u32(0)));
    expect(evaluate(observation).scalar == 42, "Church list's two folds did not execute");
}

struct Oracle : sequentir::TypeOracle {
    unsigned primitives = 0;
    void compatible(const sequentir::Type& from, const sequentir::Type& to) override {
        expect(from == to, "oracle got mismatched scalar cuts");
    }
    void primitive(const std::string&, const std::vector<sequentir::Type>&, const sequentir::Type&) override {
        ++primitives;
    }
};

void residual_control() {
    auto t = Type::variable("T");
    auto choose = [&](const char* value) {
        return type_lambda("T", lambda("x", t, lambda("y", t, variable(value))));
    };
    auto select = branch(equal(u32(3), u32(4)), choose("x"), choose("y"));
    auto call = apply(apply(type_apply(select, word), u32(11)), u32(42));
    Oracle oracle;
    expect(evaluate(call, 1000000, &oracle).scalar == 42 && oracle.primitives == 1,
           "a residual branch returning a quantified function did not run through the core oracle");

    auto use_twice = let("n", add(u32(19), u32(2)), add(variable("n"), variable("n")));
    oracle.primitives = 0;
    expect(evaluate(use_twice, 1000000, &oracle).scalar == 42 && oracle.primitives == 2,
           "elaboration duplicated a strict scalar let binding");

    auto delayed = type_lambda("T", add(u32(21), u32(21)));
    oracle.primitives = 0;
    expect(evaluate(let("unused", delayed, u32(42)), 1000000, &oracle).scalar == 42 &&
           oracle.primitives == 0, "CBV forced the body of an unused type abstraction");
    expect(evaluate(type_apply(delayed, truth), 1000000, &oracle).scalar == 42 &&
           oracle.primitives == 1, "type application did not force the abstraction body");

    core::Machine simple(elaborate(branch(boolean(true), u32(42), u32(0))),
                         core::Strategy::call_by_value);
    while (simple.step()) {}
    auto fuel = simple.statistics().steps;
    auto slow = add(u32(18), add(u32(4), u32(20)));
    expect(evaluate(branch(boolean(true), u32(42), slow), fuel).scalar == 42,
           "core evaluated the unselected residual branch");
    rejects([&] { evaluate(branch(boolean(false), u32(0), slow), fuel); }, "fuel exhausted");
}

void typing_errors() {
    auto t = Type::variable("T");
    rejects([&] { check(type_lambda("T", lambda("x", t, add(variable("x"), u32(1))))); },
            "known scalar");
    rejects([&] { check(lambda("x", t, variable("x"))); }, "unbound polymorphism type variable");
    rejects([&] { check(type_apply(identity(), t)); }, "unbound polymorphism type variable");
    rejects([&] { check(type_apply(u32(1), word)); }, "universal type");
    rejects([&] { check(apply(identity(), u32(1))); }, "requires a function");
    rejects([&] { check(apply(type_apply(identity(), truth), u32(1))); }, "type mismatch");
    rejects([&] { check(branch(boolean(true), u32(42), add(boolean(true), u32(1)))); }, "primitive signature");
    rejects([&] { check(cases(inject_left(u32(1), word), "x", variable("x"), "y", boolean(false))); },
            "type mismatch");
    rejects([&] { check(split(pair(unit(), unit()), "x", "x", unit())); }, "duplicate polymorphism split");
    rejects([&] { check(let("unused", identity(), variable("missing"))); }, "unbound polymorphism value");
    rejects([&] { evaluate(identity()); }, "first-order result");
    rejects([&] { Type(sequentir::Type::parse("lin:u32")); }, "unrestricted");
}

} // namespace

int main() {
    try {
        type_operations();
        universal_values();
        shadowing();
        existentials();
        algebraic_data();
        church_list();
        residual_control();
        typing_errors();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
