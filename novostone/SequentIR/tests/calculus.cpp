#include "sequentir/calculus.hpp"

#include <iostream>
#include <string_view>

namespace {

using namespace sequentir::calculus;
using sequentir::Error;
using sequentir::Usage;

const Type word;
const Type truth(sequentir::Type::parse("bool"));
const Type linear(sequentir::Type::parse("lin:u32"));
const Type affine(sequentir::Type::parse("aff:u32"));
constexpr auto value = Strategy::call_by_value;
constexpr auto name = Strategy::call_by_name;
constexpr auto need = Strategy::call_by_need;
constexpr auto structured = Discipline::structured;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Test>
void rejects(Test test, std::string_view expected) {
    try {
        test();
    } catch (const Error& error) {
        if (std::string_view(error.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected rejection: " + std::string(expected));
}

Producer add(Producer left, Producer right) {
    return primitive("add", {left, right}, word.scalar());
}

Producer acquire(Producer payload, const Type& type) {
    return primitive("acquire", {payload}, type.scalar());
}

Producer release(Producer token) { return primitive("release", {token}, word.scalar()); }
Command result(Producer term) { return cut(term, halt(word)); }

void returns(const Program& program, Strategy strategy, std::uint32_t expected) {
    auto answer = evaluate(program, strategy);
    check(answer.type == program.result && answer.scalar == expected, "wrong calculus result");
}

void higher_order_preservation() {
    auto arrow = Type::arrow(word, word);
    Binding x{"x", word}, y{"y", word}, f{"f", arrow}, out{"out", word};
    auto inc = lambda(x, add(variable(x), u32(1)));
    auto twice = lambda(f, lambda(x, mu(out,
        cut(variable(f), apply(variable(x), mu_tilde(y,
            cut(variable(f), apply(variable(y), covariable(out)))))))));
    check(type_of(twice) == Type::arrow(arrow, arrow), "wrong higher-order introduction type");

    Program program{word, cut(twice, apply(inc, apply(u32(20), halt(word)))), structured};
    for (auto strategy : {value, name, need}) {
        Machine machine(program, strategy);
        check(machine.current_cut_type() == Type::arrow(arrow, arrow), "wrong initial cut type");
        rejects([&] { (void)machine.result(); }, "has not halted");
        bool saw_arrow = false, saw_word = false;
        while (!machine.halted()) {
            auto focused = machine.current_cut_type();
            check(focused == Type::arrow(arrow, arrow) || focused == arrow || focused == word,
                  "unexpected cut type during higher-order reduction");
            saw_arrow |= focused == arrow;
            saw_word |= focused == word;
            check(machine.step() && machine.statistics().steps < 200, "machine failed to make progress");
        }
        check(saw_arrow && saw_word, "machine did not reduce through intermediate cut types");
        check(machine.result().type == word && machine.result().scalar == 22,
              "answer type or value was not preserved");
        check(!machine.current_cut_type() && !machine.step(), "halted machine changed state");
        auto steps = machine.statistics().steps;
        check(evaluate(program, strategy, steps).scalar == 22, "exact fuel budget failed");
        rejects([&] { evaluate(program, strategy, steps - 1); }, "fuel exhausted");
        rejects([&] { evaluate(program, strategy, 0); }, "fuel exhausted");
    }
}

void lexical_scope() {
    Binding x{"x", word}, ignored{"ignored", word}, f{"f", Type::arrow(word, word)};
    Program capture{word, cut(u32(17), mu_tilde(x,
        cut(lambda(ignored, variable(x)), mu_tilde(f,
            cut(u32(99), mu_tilde(x,
                cut(variable(f), apply(variable(x), halt(word))))))))), structured};
    for (auto strategy : {value, name, need}) returns(capture, strategy, 17);

    // Same names in both namespaces, with a second covariable named x shadowing
    // the outer one only inside the producer, never in the consumer's body.
    Program shadow{word, cut(u32(5), mu_tilde(x, result(mu(x,
        cut(mu(x, cut(variable(x), covariable(x))), mu_tilde(ignored,
            cut(add(variable(ignored), variable(x)), covariable(x)))))))), structured};
    for (auto strategy : {value, name, need}) returns(shadow, strategy, 10);
}

void classical_control() {
    Binding x{"x", word}, out{"out", word};
    Program critical{word, cut(mu(out, result(u32(11))), mu_tilde(x, result(u32(22))))};
    returns(critical, value, 11);
    returns(critical, name, 22);
    rejects([&] { evaluate(critical, need); }, "requires the structured");

    auto escape = mu(out, result(u32(9)));
    Program argument{word, cut(lambda(x, u32(5)), apply(escape, halt(word)))};
    returns(argument, value, 9);
    returns(argument, name, 5);

    Program strict_order{word, result(add(escape, mu(out, result(u32(8)))))};
    returns(strict_order, value, 9);
    returns(strict_order, name, 9);

    Binding saved{"saved", Type::arrow(word, word)}, y{"y", word};
    auto resume = lambda(x, mu(out,
        cut(lambda(y, add(variable(x), variable(y))), covariable(saved))));
    Program restart{word, cut(mu(saved, cut(resume, covariable(saved))), apply(u32(9), halt(word)))};
    returns(restart, value, 18);
    returns(restart, name, 18);
    restart.discipline = structured;
    rejects([&] { verify(restart); }, "nonlocal continuation");
}

void sharing() {
    Binding x{"x", word}, out{"out", word};
    auto thunk = mu(out, cut(add(u32(20), u32(1)), covariable(out)));
    Program program{word, cut(thunk, mu_tilde(x, result(add(variable(x), variable(x))))), structured};
    Machine by_value(program, value), by_name(program, name), by_need(program, need);
    for (auto* machine : {&by_value, &by_name, &by_need}) {
        while (machine->step()) check(machine->statistics().steps < 100, "sharing test did not halt");
        check(machine->result().scalar == 42, "sharing changed the program result");
    }
    check(by_value.statistics().thunk_evaluations == 0, "CBV created a thunk demand");
    check(by_name.statistics().thunk_evaluations == 2 && by_name.statistics().memo_hits == 0,
          "CBN did not re-evaluate the suspended computation");
    check(by_need.statistics().thunk_evaluations == 1 && by_need.statistics().memo_hits == 1,
          "need did not share the demanded result");
    check(by_need.statistics().steps < by_name.statistics().steps, "memoization did not avoid work");
    Program unused{word, cut(thunk, mu_tilde(x, result(u32(13)))), structured};
    Machine unused_need(unused, need);
    while (unused_need.step()) {}
    check(unused_need.result().scalar == 13 && unused_need.statistics().thunk_evaluations == 0,
          "need forced an unused binding");

    Binding product{"product", Type::product(word, word)}, y{"y", word};
    Program fields{word, cut(pair(thunk, u32(0)), mu_tilde(product,
        cut(variable(product), split(x, y,
            cut(variable(product), split(y, {"unused", word},
                result(add(variable(x), variable(y))))))))), structured};
    Machine need_fields(fields, need);
    while (need_fields.step()) check(need_fields.statistics().steps < 100, "pair demands did not halt");
    check(need_fields.result().scalar == 42 && need_fields.statistics().thunk_evaluations == 2 &&
          need_fields.statistics().memo_hits == 2, "need did not share a constructor and its field");
}

void connectives() {
    Binding number{"number", word}, other{"other", word}, flag{"flag", truth}, out{"out", word};
    auto on_left = cut(variable(number), halt(word));
    auto on_right = cut(variable(flag), branch(result(u32(2)), result(u32(3))));
    auto choose = cases(number, on_left, flag, on_right);
    for (auto strategy : {value, name, need}) {
        returns({word, cut(inject_left(u32(1), truth), choose), structured}, strategy, 1);
        returns({word, cut(inject_right(word, boolean(false)), choose), structured}, strategy, 3);
        returns({word, cut(unit(), discard_unit(result(u32(4)))), structured}, strategy, 4);
    }

    auto escape = mu(out, result(u32(9)));
    Program product{word, cut(pair(u32(5), escape), split(number, other, on_left))};
    returns(product, value, 9);
    returns(product, name, 5);
    Program sum{word, cut(inject_left(escape, truth),
                        cases(number, result(u32(5)), flag, on_right))};
    returns(sum, value, 9);
    returns(sum, name, 5);

    auto tagged = Type::sum(word, truth);
    auto answer = evaluate({tagged, cut(inject_right(word, boolean(true)), halt(tagged)), structured}, need);
    check(answer.type == tagged && !answer.scalar && answer.injection == Side::right,
          "sum head observation did not preserve the injection");
}

void resources() {
    Binding l{"l", linear}, a{"a", affine}, out{"out", word};
    auto token = acquire(u32(14), linear);
    auto optional = acquire(u32(6), affine);
    auto product = Type::product(linear, affine);
    check(product.usage() == Usage::linear && Type::sum(word, affine).usage() == Usage::affine &&
          Type::arrow(linear, affine).usage() == Usage::unrestricted, "wrong compound resource usage");

    auto use_both = result(add(release(variable(l)), release(variable(a))));
    auto use_linear = result(release(variable(l)));
    auto destructure = [&](bool flag) {
        return Program{word, cut(pair(token, optional), split(l, a,
            cut(boolean(flag), branch(use_both, use_linear)))), structured};
    };
    returns(destructure(true), value, 20);
    returns(destructure(false), value, 14);
    rejects([&] { evaluate(destructure(false), name); }, "require call-by-value");
    rejects([&] { evaluate(destructure(false), need); }, "require call-by-value");

    Program function{word, cut(lambda(l, release(variable(l))), apply(token, halt(word))), structured};
    returns(function, value, 14);
    Program local_mu{word, cut(token, mu_tilde(l,
        result(mu(out, cut(release(variable(l)), covariable(out)))))), structured};
    returns(local_mu, value, 14);

    Binding number{"number", word}, p{"p", product};
    auto choose = cases(l, use_linear, number, result(variable(number)));
    returns({word, cut(inject_left(token, word), choose), structured}, value, 14);
    returns({word, cut(inject_right(linear, u32(3)), choose), structured}, value, 3);
    auto copy = primitive("copy", {token}, linear.scalar());
    check(evaluate({linear, cut(copy, halt(linear)), structured}, value).scalar == 14,
          "qualified output did not preserve the token payload");

    rejects([&] { verify({word, cut(token, mu_tilde(l, result(u32(0)))), structured}); }, "unused linear");
    rejects([&] { verify({word, cut(optional, mu_tilde(a,
        result(add(release(variable(a)), release(variable(a)))))), structured}); }, "reused qualified");
    rejects([&] { verify({word, cut(token, mu_tilde(l,
        cut(boolean(false), branch(use_linear, result(u32(0)))))), structured}); }, "use linear");
    rejects([&] { verify({word, cut(token, mu_tilde(l,
        cut(lambda(number, release(variable(l))), apply(u32(0), halt(word))))), structured}); },
        "lambda captures");
    rejects([&] { verify({word, cut(pair(token, optional), mu_tilde(p, result(u32(0)))), structured}); },
        "unused linear");
    rejects([&] { verify({word, cut(inject_left(token, word),
        cases(l, result(u32(0)), number, result(variable(number)))), structured}); }, "unused linear");
    rejects([&] { verify({linear, cut(token, halt(linear))}); }, "require the structured");
}

void linear_connectives() {
    auto one = Type::tensor_unit();
    Binding l{"l", linear}, u{"u", one}, x{"x", word}, y{"y", word};
    auto token = acquire(u32(40), linear);
    auto consume_unit = cut(variable(u), discard_tensor_unit(result(release(variable(l)))));
    auto product = tensor(token, tensor_unit());
    check(type_of(product) == Type::tensor(linear, one), "wrong tensor introduction type");
    returns({word, cut(product, split_tensor(l, u, consume_unit)), structured}, value, 40);

    auto labeled = Type::plus(word, word);
    auto sum = plus_cases(x, result(add(release(variable(l)), variable(x))),
                          y, result(add(release(variable(l)), variable(y))));
    for (auto side : {Side::left, Side::right}) {
        auto variant = side == Side::left ? plus_left(u32(1), word) : plus_right(word, u32(2));
        auto head = evaluate({labeled, cut(variant, halt(labeled)), structured}, value);
        check(head.type == labeled && head.injection == side, "linear plus lost its tag or type");
        auto expected = side == Side::left ? 41u : 42u;
        returns({word, cut(token, mu_tilde(l, cut(variant, sum))), structured}, value, expected);
    }
    auto resource_cases = plus_cases(u, cut(variable(u), discard_tensor_unit(result(u32(0)))),
                                     l, result(release(variable(l))));
    returns({word, cut(plus_left(tensor_unit(), linear), resource_cases), structured}, value, 0);
    returns({word, cut(plus_right(one, token), resource_cases), structured}, value, 40);

    auto choice = Type::with(word, word);
    Binding out{"out", word}, saved{"saved", choice}, shadow{"l", word};
    auto left = release(variable(l));
    auto right = mu(out, cut(tensor_unit(), discard_tensor_unit(
        cut(add(release(variable(l)), u32(1)), covariable(out)))));
    auto selected = mu_tilde(x, result(add(variable(x), variable(shadow))));
    for (auto side : {Side::left, Side::right}) {
        auto project = side == Side::left ? project_left(selected, word) : project_right(word, selected);
        auto selection = cut(u32(1), mu_tilde(shadow, cut(variable(saved), project)));
        Program program{word, cut(token, mu_tilde(l, cut(with(left, right),
                                                   mu_tilde(saved, selection)))), structured};
        Machine machine(program, value);
        bool saw_choice = false, saw_unit = false;
        while (!machine.halted()) {
            auto focused = machine.current_cut_type();
            check(focused == word || focused == linear || focused == choice || focused == one,
                  "unexpected cut type during additive projection");
            saw_choice |= focused == choice;
            saw_unit |= focused == one;
            check(machine.step() && machine.statistics().steps < 100, "additive projection did not halt");
        }
        check(saw_choice && saw_unit == (side == Side::right), "with forced an unselected branch");
        check(machine.result().type == word && machine.result().scalar == (side == Side::left ? 41u : 42u),
              "projection lost its definition environment or continuation");
    }
}

void linear_closures() {
    auto one = Type::tensor_unit();
    auto arrow = Type::linear_arrow(one, word);
    Binding l{"l", linear}, u{"u", one}, f{"f", arrow}, out{"out", word}, send{"send", arrow};
    auto body = mu(out, cut(variable(u), discard_tensor_unit(
        cut(release(variable(l)), covariable(out)))));
    auto closure = linear_lambda(u, body);
    auto pass = mu(send, cut(closure, covariable(send)));
    Program program{word, cut(acquire(u32(42), linear), mu_tilde(l,
        cut(pass, mu_tilde(f, cut(variable(f), linear_apply(tensor_unit(), halt(word))))))), structured};
    check(type_of(closure) == arrow, "wrong linear implication introduction type");
    returns(program, value, 42);

    auto reusable_type = Type::arrow(word, word);
    Binding x{"x", word}, g{"g", reusable_type};
    auto reusable = lambda(x, add(variable(x), u32(1)));
    auto one_shot = linear_lambda(g, mu(out, cut(variable(g), apply(u32(41), covariable(out)))));
    returns({word, cut(one_shot, linear_apply(reusable, halt(word))), structured}, value, 42);
}

void linear_exponential() {
    auto one = Type::tensor_unit();
    auto bang = Type::bang(linear);
    Binding n{"n", word}, boxed{"boxed", bang}, out{"out", linear};
    Binding first{"first", linear}, second{"second", linear};
    auto body = mu(out, cut(tensor_unit(), discard_tensor_unit(
        cut(acquire(variable(n), linear), covariable(out)))));
    auto box = promote(body);
    auto both = result(add(release(variable(first)), release(variable(second))));
    auto use_twice = derelict(mu_tilde(first,
        cut(variable(boxed), derelict(mu_tilde(second, both)))));
    auto program = [&](Command use) {
        return Program{word, cut(u32(21), mu_tilde(n, cut(box, mu_tilde(boxed, use)))), structured};
    };
    check(type_of(box) == bang && bang.first() == linear && bang.usage() == Usage::unrestricted,
          "wrong promotion type or usage");
    check(bang == Type::bang(Type(sequentir::Type::parse("lin:u32"))) &&
          bang != Type::bang(word) && bang.str() == "!lin:u32", "incorrect exponential type equality");
    rejects([&] { (void)bang.second(); }, "no second component");

    auto count_unit_steps = [&](const Program& entry, std::uint32_t expected) {
        Machine machine(entry, value);
        unsigned unit_steps = 0;
        while (!machine.halted()) {
            auto focused = machine.current_cut_type();
            check(focused == bang || focused == one || focused == linear || focused == word,
                  "unexpected cut type during dereliction");
            unit_steps += focused == one;
            check(machine.step() && machine.statistics().steps < 100, "exponential did not halt");
        }
        check(machine.result().type == word && machine.result().scalar == expected,
              "exponential lost the answer type or value");
        return unit_steps;
    };
    auto unused = program(result(u32(42)));
    auto once = program(cut(variable(boxed), derelict(mu_tilde(first, result(release(variable(first)))))));
    auto twice = program(cut(u32(0), mu_tilde(n, cut(variable(boxed), use_twice))));
    auto single_replay = count_unit_steps(once, 21);
    check(count_unit_steps(unused, 42) == 0 && single_replay > 0 &&
          count_unit_steps(twice, 42) == 2 * single_replay, "promotion must replay only at dereliction");
}

void invalid_linear_derivations() {
    auto one = Type::tensor_unit();
    auto product = Type::tensor(word, word);
    auto sum = Type::plus(word, word);
    auto choice = Type::with(word, word);
    auto arrow = Type::linear_arrow(word, word);
    auto token = acquire(u32(42), linear);
    Binding l{"l", linear}, a{"a", affine}, u{"u", one}, out{"out", word}, x{"x", word}, y{"y", word};
    Binding f{"f", arrow}, w{"w", choice}, p{"p", product}, s{"s", sum};

    check(one.usage() == Usage::linear && product.usage() == Usage::linear && sum.usage() == Usage::linear &&
          choice.usage() == Usage::linear && arrow.usage() == Usage::linear,
          "linear connective has a non-linear outer usage");
    for (const auto& bound : {std::pair{tensor_unit(), u}, std::pair{tensor(u32(0), u32(1)), p},
                              std::pair{plus_left(u32(0), word), s}, std::pair{with(u32(0), u32(1)), w},
                              std::pair{linear_lambda(x, variable(x)), f}}) {
        const auto& term = bound.first;
        const auto& binding = bound.second;
        rejects([&] { verify({word, cut(term, mu_tilde(binding, result(u32(0)))), structured}); },
                "unused linear");
        auto doubled = tensor(variable(binding), variable(binding));
        auto doubled_type = type_of(doubled);
        rejects([&] { verify({doubled_type,
            cut(term, mu_tilde(binding, cut(doubled, halt(doubled_type)))), structured}); }, "reused qualified");
    }

    auto reject_cut = [&](Producer term, Consumer consumer) {
        rejects([&] { verify({word, cut(term, consumer), structured}); }, "type mismatch");
    };
    reject_cut(tensor_unit(), discard_unit(result(u32(0))));
    reject_cut(tensor(u32(0), u32(1)), split(x, y, result(u32(0))));
    reject_cut(plus_left(u32(0), word), cases(x, result(u32(0)), y, result(u32(1))));
    reject_cut(with(u32(0), u32(1)), project_left(halt(word), truth));
    reject_cut(linear_lambda(x, variable(x)), apply(u32(0), halt(word)));
    reject_cut(promote(tensor_unit()), derelict(halt(word)));

    rejects([&] { verify({word, cut(token, mu_tilde(l,
        cut(with(release(variable(l)), u32(0)), project_left(halt(word), word)))), structured}); }, "use linear");
    rejects([&] { verify({word, cut(token, mu_tilde(l,
        cut(plus_left(u32(0), word), plus_cases(x, result(release(variable(l))), y, result(u32(0)))))),
        structured}); }, "use linear");
    auto maybe_release = with(release(variable(a)), u32(0));
    auto optional = acquire(u32(42), affine);
    auto project_and_reuse = project_right(word, mu_tilde(x, result(release(variable(a)))));
    rejects([&] { verify({word, cut(optional,
        mu_tilde(a, cut(maybe_release, project_and_reuse))), structured}); }, "reused qualified");
    rejects([&] { verify({word,
        cut(linear_lambda(u, u32(0)), linear_apply(tensor_unit(), halt(word))), structured}); }, "unused linear");

    auto captures = [&](const Binding& binding, Producer resource) {
        auto closure = linear_lambda(x, release(variable(binding)));
        auto box = promote(closure);
        rejects([&] { verify({type_of(box),
            cut(resource, mu_tilde(binding, cut(box, halt(type_of(box))))), structured}); }, "promotion captures");
        auto reusable = lambda(x, closure);
        rejects([&] { verify({type_of(reusable),
            cut(resource, mu_tilde(binding, cut(reusable, halt(type_of(reusable))))), structured}); },
            "lambda captures");
    };
    captures(l, token);
    captures(a, optional);

    auto escape = mu(x, cut(u32(5), covariable(out)));
    for (auto body : {cut(with(u32(0), escape), project_left(covariable(out), word)),
                      cut(promote(escape), derelict(covariable(out))),
                      cut(linear_lambda(y, escape), linear_apply(u32(0), covariable(out)))}) {
        rejects([&] { verify({word, result(mu(out, body)), structured}); }, "nonlocal continuation");
    }
    auto abort = mu(x, result(u32(0)));
    rejects([&] { verify({word, cut(promote(abort), derelict(halt(word))), structured}); }, "nonlocal halt");

    auto box = promote(u32(42));
    rejects([&] { verify({word, cut(box, derelict(halt(word)))}); }, "require the structured");
    for (auto strategy : {name, need})
        rejects([&] { evaluate({word, cut(box, derelict(halt(word))), structured}, strategy); },
                "require call-by-value");
    // Even an unused branch of a type or an ordinary arrow's domain carries the restriction.
    auto nested = lambda({"g", Type::bang(word)}, u32(0));
    rejects([&] { verify({type_of(nested), cut(nested, halt(type_of(nested)))}); }, "require the structured");
}

void invalid_derivations() {
    Binding x{"x", word};
    rejects([&] { verify({word, result(variable(x))}); }, "unbound calculus variable");
    rejects([&] { verify({word, cut(u32(0), covariable(x))}); }, "unbound calculus covariable");
    rejects([&] { verify({word, cut(u32(0), mu_tilde(x, cut(variable({"x", truth}), halt(truth))))}); },
        "type mismatch");
    rejects([&] { verify({word, result(boolean(true))}); }, "type mismatch");
    rejects([&] { verify({word, cut(lambda(x, variable(x)), apply(boolean(true), halt(word)))}); },
        "type mismatch");
    rejects([&] { verify({word, cut(pair(u32(0), u32(1)), split(x, x, result(u32(2))))}); },
        "duplicate calculus split");
    rejects([&] { verify({word, cut(boolean(true), branch(result(u32(1)), result(variable(x))))}); },
        "unbound calculus variable");
    rejects([&] { verify({word, result(mu(x, result(u32(0)))), structured}); }, "nonlocal halt");
    rejects([&] { verify({word, {}}); }, "missing calculus command");
    rejects([&] { verify({word, cut({}, halt(word))}); }, "missing calculus producer");
    rejects([&] { verify({word, result(primitive("call.foreign", {}, word.scalar()))}); },
        "unknown calculus primitive");
    rejects([&] { verify({word, result(primitive("add", {u32(0)}, word.scalar()))}); }, "arity");
    rejects([&] { verify({word, result(add(boolean(true), u32(1)))}); }, "signature");
    rejects([&] { verify({word, result(release(u32(0))), structured}); }, "qualified operand");
    rejects([&] { verify({word, result(acquire(u32(0), word)), structured}); }, "qualified result");

    auto deep = result(u32(0));
    for (unsigned i = 0; i < 520; ++i) deep = cut(unit(), discard_unit(deep));
    rejects([&] { verify({word, deep}); }, "syntax depth");
}

struct ScalarOracle : sequentir::TypeOracle {
    unsigned cuts = 0, primitives = 0;
    void compatible(const sequentir::Type& from, const sequentir::Type& to) override {
        check(from == to, "scalar oracle got an inconsistent cut");
        ++cuts;
    }
    void primitive(const std::string& op, const std::vector<sequentir::Type>& operands,
                   const sequentir::Type& output) override {
        check(op == "add" && operands == std::vector<sequentir::Type>(2, word.scalar()) &&
              output == word.scalar(), "scalar oracle got an inconsistent primitive");
        ++primitives;
    }
};

void scalar_compatibility() {
    // Compare the v1 interpreter's actual operations, including wraparound,
    // unsigned comparisons, and shifts with an out-of-range amount.
    for (const std::string op : {"add", "sub", "mul", "and", "or", "xor", "shl", "shr",
                                 "eq", "ne", "lt", "le", "gt", "ge"}) {
        auto comparison = op == "eq" || op == "ne" || op == "lt" || op == "le" || op == "gt" || op == "ge";
        const auto& type = comparison ? truth : word;
        auto scalar = sequentir::parse("sequent 1\nfunc main " + type.str() +
            "\njoin entry a:u32 b:u32\ncut " + op + " a b -> r:" + type.str() + "\nreturn r\nend\n");
        for (auto operands : {std::pair{0xffffffffu, 33u}, std::pair{0u, 0xffffffffu},
                              std::pair{33u, 33u}}) {
            auto expected = sequentir::evaluate(scalar, "main", {operands.first, operands.second});
            auto term = primitive(op, {u32(operands.first), u32(operands.second)}, type.scalar());
            returns({type, cut(term, halt(type)), structured}, value, expected);
        }
    }

    auto scalar = sequentir::parse("sequent 1\nfunc main u32\njoin entry\n"
        "cut acquire 42 -> a:lin:u32\ncut copy a -> c:lin:u32\ncut release c -> v:u32\nreturn v\nend\n");
    Binding token{"token", linear}, copied{"copied", linear};
    auto entry = cut(acquire(u32(42), linear), mu_tilde(token,
        cut(primitive("copy", {variable(token)}, linear.scalar()),
            mu_tilde(copied, result(release(variable(copied)))))));
    returns({word, entry, structured}, value, sequentir::evaluate(scalar, "main", {}));

    ScalarOracle oracle;
    Program program{word, result(add(u32(2), u32(3)))};
    check(evaluate(program, value, 100, &oracle).scalar == 5 && oracle.cuts == 1 && oracle.primitives == 1,
          "calculus did not check scalar judgments with the oracle");
}

} // namespace

int main() {
    try {
        higher_order_preservation();
        lexical_scope();
        classical_control();
        sharing();
        connectives();
        resources();
        linear_connectives();
        linear_closures();
        linear_exponential();
        invalid_linear_derivations();
        invalid_derivations();
        scalar_compatibility();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
