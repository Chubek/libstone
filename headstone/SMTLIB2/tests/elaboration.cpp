#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/elaboration.hpp>
#include <smtlib2/solver.hpp>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace smtlib2;

namespace {

// An independent call-by-value interpreter for the concrete Boolean term
// syntax. It keeps lexical scopes of *values* and substitutes arguments for
// parameters, so it shares no traversal, substitution or sharing logic with
// normalize_bool; only the token syntax and the Core operator meanings are
// common ground.
class Interpreter {
public:
    Interpreter(const BoolEnvironment& env, std::map<std::string, bool> constants)
        : env_(env), constants_(std::move(constants)) {}

    bool eval(const SExpr& e) {
        if (!e.is_list) {
            const auto name = bool_symbol(e);
            if (name == "true") return true;
            if (name == "false") return false;
            const auto declaration = env_.find(name);
            if (declaration != env_.end() && declaration->second.body
                && declaration->second.parameters.empty())
                return eval(*declaration->second.body);
            return lookup(name);
        }
        const auto& xs = e.children;
        if (!xs[0].is_list && xs[0].atom == "let") {
            std::map<std::string, bool> bindings;
            // Every right-hand side is evaluated before any binding is visible.
            for (const auto& binding : xs[1].children)
                bindings.emplace(bool_symbol(binding.children[0]), eval(binding.children[1]));
            scopes_.push_back(std::move(bindings));
            const bool result = eval(xs[2]);
            scopes_.pop_back();
            return result;
        }
        const auto head = bool_symbol(xs[0]);
        std::vector<bool> arguments;
        for (std::size_t i = 1; i < xs.size(); ++i) arguments.push_back(eval(xs[i]));
        if (is_bool_builtin(head)) return builtin(head, arguments);
        for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope)
            if (scope->count(head)) throw std::runtime_error("local used as a function: " + head);
        const auto declaration = env_.at(head);
        if (!declaration.body) throw std::runtime_error("uninterpreted application: " + head);
        std::map<std::string, bool> bindings;
        for (std::size_t i = 0; i < declaration.parameters.size(); ++i)
            bindings.emplace(declaration.parameters[i], arguments[i]);
        scopes_.push_back(std::move(bindings));
        const bool result = eval(*declaration.body);
        scopes_.pop_back();
        return result;
    }

private:
    bool lookup(const std::string& name) const {
        for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
            const auto found = scope->find(name);
            if (found != scope->end()) return found->second;
        }
        return constants_.at(name);
    }

    static bool builtin(const std::string& head, const std::vector<bool>& a) {
        if (head == "not") return !a[0];
        if (head == "and") {
            for (bool value : a) if (!value) return false;
            return true;
        }
        if (head == "or") {
            for (bool value : a) if (value) return true;
            return false;
        }
        if (head == "xor") {
            bool result = false;
            for (bool value : a) result = result != value;
            return result;
        }
        if (head == "=") {
            for (bool value : a) if (value != a[0]) return false;
            return true;
        }
        if (head == "distinct") {
            for (std::size_t i = 0; i < a.size(); ++i)
                for (std::size_t j = i + 1; j < a.size(); ++j)
                    if (a[i] == a[j]) return false;
            return true;
        }
        if (head == "ite") return a[0] ? a[1] : a[2];
        if (head == "=>") {
            for (std::size_t i = 0; i + 1 < a.size(); ++i) if (!a[i]) return true;
            return a.back();
        }
        throw std::runtime_error("unknown builtin: " + head);
    }

    const BoolEnvironment& env_;
    std::map<std::string, bool> constants_;
    std::vector<std::map<std::string, bool>> scopes_;
};

// Deterministic xorshift source of well-sorted terms over the three constants,
// two definitions, simultaneous `let` shadowing and every Core connective.
class Formulas {
public:
    unsigned draw(unsigned n) {
        bits_ ^= bits_ << 13;
        bits_ ^= bits_ >> 17;
        bits_ ^= bits_ << 5;
        return bits_ % n;
    }

    std::string term(unsigned depth) {
        static const char* leaves[] = {"a", "b", "c", "true", "false", "a", "b"};
        static const char* connectives[] = {"and", "or", "xor", "=>", "=", "distinct"};
        if (!depth || !draw(4)) return leaves[draw(7)];
        switch (draw(7)) {
        case 0: return "(not " + term(depth - 1) + ")";
        case 1: case 2: case 3: {
            const auto op = draw(6);
            const auto count = op < 4 ? 2 + draw(3) : 2 + draw(2);
            std::string out = std::string("(") + connectives[op];
            for (unsigned i = 0; i < count; ++i) out += " " + term(depth - 1);
            return out + ")";
        }
        case 4:
            return "(ite " + term(depth - 1) + " " + term(depth - 1) + " " + term(depth - 1) + ")";
        case 5: {
            // A simultaneous let: no right-hand side sees the others, and the
            // bound names may shadow the constants.
            static const char* names[] = {"a", "b", "d"};
            const auto count = 1 + draw(2);
            std::string out = "(let (";
            for (unsigned i = 0; i < count; ++i)
                out += std::string(i ? " (" : "(") + names[i] + " " + term(depth - 1) + ")";
            return out + ") " + term(depth - 1) + ")";
        }
        default: {
            // g captures c and h binds c internally, so both exercise the
            // template's free constants and parameter substitution.
            if (draw(2)) return "(g " + term(depth - 1) + " " + term(depth - 1) + ")";
            return "(h " + term(depth - 1) + ")";
        }
        }
    }

private:
    std::uint32_t bits_ = 0x1234567U;
};

// The normalizer reads stored templates, exactly as Session::define builds
// them; the interpreter reads the same definitions as raw source, so it never
// depends on how a body is encoded internally.
struct Corpus {
    BoolEnvironment templates;
    BoolEnvironment raw;
};

Corpus definitions() {
    Corpus corpus;
    for (const char* name : {"a", "b", "c"})
        corpus.templates[name] = corpus.raw[name] = {};
    const BoolEnvironment constants = corpus.raw;
    const struct { const char* name; const char* parameters; const char* body; } sources[] = {
        {"g", "x y", "(and x (or y c))"},
        {"h", "p", "(let ((c p)) (not c))"}
    };
    for (const auto& source : sources) {
        std::vector<std::string> parameters;
        for (std::string_view rest = source.parameters; !rest.empty();) {
            const auto space = rest.find(' ');
            const auto name = rest.substr(0, space);
            parameters.emplace_back(name);
            rest.remove_prefix(space == std::string_view::npos ? rest.size() : space + 1);
        }
        const auto body = parse(source.body).front();
        corpus.templates[source.name] = {parameters, normalize_bool(body, constants, parameters)};
        corpus.raw[source.name] = {parameters, body};
    }
    return corpus;
}

void differential_against_an_interpreter() {
    const auto corpus = definitions();
    Formulas formulas;
    std::size_t compared = 0;
    for (unsigned test = 0; test < 1500; ++test) {
        const auto text = formulas.term(1 + formulas.draw(4));
        const SExpr syntax = parse(text).front();
        const auto normalized = normalize_bool(syntax, corpus.templates);
        for (unsigned valuation = 0; valuation != 8; ++valuation) {
            const std::map<std::string, bool> constants{{"a", (valuation & 1U) != 0},
                                                        {"b", (valuation & 2U) != 0},
                                                        {"c", (valuation & 4U) != 0}};
            const bool expected = Interpreter(corpus.raw, constants).eval(syntax);
            bool actual = !expected;
            if (!BoolSolver::evaluate(normalized, constants, actual))
                throw std::runtime_error("normalized term was not evaluable: " + text);
            if (actual != expected)
                throw std::runtime_error("normalization disagreed with the interpreter: " + text
                                         + " normalized to " + print(normalized));
            ++compared;
        }
    }
    assert(compared == 1500 * 8);
}

void recursive_unfolding_boundaries() {
    BoolEnvironment env;
    env["f"] = {{"x"}, parse("(ite x true (f true))").front(), true};
    BoolNormalizationLimits limits;
    limits.max_recursion = 2;
    assert(print(normalize_bool(parse("(f false)").front(), env, {}, limits)) == "true");
    limits.max_recursion = 1;
    try { normalize_bool(parse("(f false)").front(), env, {}, limits); assert(false); }
    catch (const UnsupportedBool& e) { assert(e.category() == ErrorCategory::resource_limit); }
    assert(print(normalize_bool(parse("(f true)").front(), env, {}, limits)) == "true");
    limits.max_recursion = 0;
    try { normalize_bool(parse("(f true)").front(), env, {}, limits); assert(false); }
    catch (const UnsupportedBool& e) { assert(e.category() == ErrorCategory::resource_limit); }
}

void templates_are_required_to_be_normalized() {
    // A stored body is a template produced by normalize_bool. Supplying a raw
    // term instead is reported precisely rather than as an opaque free symbol.
    BoolEnvironment env;
    env["c"] = {};
    env["p"] = {{"x"}, parse("x").front()};
    try {
        normalize_bool(parse("(p c)").front(), env);
        throw std::runtime_error("a raw body was accepted as a template");
    } catch (const Error& error) {
        assert(std::string(error.what()).find("unsubstituted parameter") != std::string::npos);
    }
    // An uninterpreted constant may not be applied and a nullary definition
    // expands wherever it appears.
    env["n"] = {{}, parse("c").front()};
    assert(print(normalize_bool(parse("(and n c)").front(), env)) == "(and c c)");
}

void parameters_do_not_capture_constants() {
    // Expansion inlines a captured constant into the using template. Naming a
    // parameter like that constant must not rebind it: parameters are stored
    // as markers, so the bare atom still denotes the constant.
    BoolEnvironment env;
    env["x"] = {};
    env["capture"] = {{"a"}, normalize_bool(parse("(and a x)").front(), env, {"a"})};
    env["pass"] = {{"x"}, normalize_bool(parse("(capture x)").front(), env, {"x"})};
    assert(print(normalize_bool(parse("(pass false)").front(), env)) == "(and false x)");
    assert(print(normalize_bool(parse("(pass x)").front(), env)) == "(and x x)");
    // The same body with a let around it keeps the let's binding local.
    assert(print(normalize_bool(parse("(let ((x true)) (pass x))").front(), env)) == "(and true x)");
}

template<class F> void invalid(F action) {
    try { action(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected invalid_argument");
}

void typed_environment() {
    TypeEnvironment env, other;
    auto boolean = env.sort("Bool");
    assert(boolean == env.sort("|Bool|"));
    assert(boolean != other.sort("Bool"));
    invalid([&] { env.declare_sort("|Bool|", 0); });
    invalid([&] { env.sort("Bool", {boolean}); });
    invalid([&] { env.sort("missing"); });
    env.declare_sort("Box", 1);
    invalid([&] { env.declare_sort("|Box|", 2); });
    invalid([&] { env.sort("Box"); });
    invalid([&] { env.sort("Box", {other.sort("Bool")}); });
    auto box = env.sort("Box", {boolean});
    assert(box == env.sort("|Box|", {boolean}));
    auto p = env.declare_symbol("p", {}, boolean);
    auto f = env.declare_symbol("f", {boolean}, box);
    auto pair = env.declare_symbol("pair", {boolean, boolean}, boolean);
    assert(p == env.lookup("|p|"));
    invalid([&] { env.declare_symbol("|p|", {}, boolean); });
    invalid([&] { env.declare_symbol("wrong", {other.sort("Bool")}, boolean); });
    auto pterm = env.apply(p);
    auto fterm = env.apply(f, {pterm});
    auto shared = pterm;
    for (int i = 0; i < 80; ++i) shared = env.apply(pair, {shared, shared});
    assert(env.type_of(shared) == boolean);
    assert(env.type_of(pterm) == boolean && env.type_of(fterm) == box);
    invalid([&] { env.apply(f); });
    invalid([&] { env.apply(p, {pterm}); });
    invalid([&] { env.apply(f, {fterm}); });
    invalid([&] { other.apply(p); });
    invalid([&] { env.lookup("not-declared"); });
    env.push();
    auto inner = env.declare_symbol("|p|", {}, box);
    auto inner_term = env.apply(inner);
    assert(env.lookup("p") == inner && inner != p);
    assert(env.valid(p) && env.valid(fterm));
    env.declare_sort("Box", 0);
    auto inner_sort = env.sort("Box");
    assert(inner_sort != box);
    env.pop();
    assert(env.lookup("p") == p && env.sort("Box", {boolean}) == box);
    assert(!env.valid(inner) && !env.valid(inner_term) && !env.valid(inner_sort));
    invalid([&] { env.type_of(inner_term); });
    env.push();
    auto temporary = env.declare_symbol("temporary", {}, boolean);
    auto dependent = env.apply(pair, {env.apply(temporary), pterm});
    env.pop();
    assert(!env.valid(dependent));
    invalid([&] { env.apply(pair, {dependent, pterm}); });
    env.push();
    auto replacement = env.declare_symbol("p", {}, box);
    assert(replacement != inner && !env.valid(inner_term));
    env.pop();
    bool root_pop_failed = false;
    try { env.pop(); } catch (const std::logic_error&) { root_pop_failed = true; }
    assert(root_pop_failed && env.valid(fterm));
    env.reset();
    assert(!env.valid(boolean) && !env.valid(p) && !env.valid(fterm) && !env.valid(shared));
    assert(env.sort("Bool") != boolean);
    invalid([&] { env.lookup("p"); });
    invalid([&] { env.declare_symbol("s", {}, box); });
}

void normalizer_categories() {
    BoolEnvironment env;
    try { normalize_bool(parse("(not true false)").front(), env); assert(false); }
    catch (const Error& e) { assert(e.category() == ErrorCategory::semantic); }
    try { normalize_bool(parse("missing").front(), env); assert(false); }
    catch (const Error& e) { assert(e.category() == ErrorCategory::semantic); }
    try { normalize_bool(parse("42").front(), env); assert(false); }
    catch (const UnsupportedBool& e) { assert(e.category() == ErrorCategory::unsupported); }
    try { normalize_bool(parse("(not)").front(), env); assert(false); }
    catch (const Error& e) { assert(e.category() == ErrorCategory::syntax); }
}

void simultaneous_let_and_shadowing() {
    BoolEnvironment env;
    env["x"] = {};
    const auto normalize = [&](const char* text) {
        return print(normalize_bool(parse(text).front(), env));
    };
    // Right-hand sides see the enclosing scope only.
    assert(normalize("(let ((x true) (y x)) y)") == "x");
    assert(normalize("(let ((x (not x))) x)") == "(not x)");
    // Inner bindings shadow outer ones, and a bound name hides a definition.
    assert(normalize("(let ((x true)) (let ((x false)) x))") == "false");
    assert(normalize("(let ((x true)) (and x x))") == "(and true true)");
    // Sharing is preserved through substitution but not observable in values.
    assert(normalize("(let ((y (or x false))) (ite y y x))") == "(ite (or x false) (or x false) x)");
}
}

int main() {
    try {
        recursive_unfolding_boundaries();
        typed_environment();
        normalizer_categories();
        simultaneous_let_and_shadowing();
        templates_are_required_to_be_normalized();
        parameters_do_not_capture_constants();
        differential_against_an_interpreter();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
