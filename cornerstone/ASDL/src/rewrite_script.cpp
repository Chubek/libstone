#include <asdl/rewrite.hpp>
#include <extens1bl.h>

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace asdl::rewrite {
namespace {
constexpr std::size_t max_wire_bytes = 1024 * 1024; // Extens1bl scalar transport.
constexpr std::size_t max_session_bytes = 16 * max_wire_bytes;
constexpr std::size_t max_list_items = 4095; // Extens1bl counts the list itself.

ex1_language select_language(std::string_view name) {
    if (name.empty() || name.size() > 32)
        throw std::invalid_argument("invalid AST rewrite script language");
    std::string lower(name);
    for (auto& ch : lower)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    if (lower == "ccamr" || lower == "lua") return EX1_CCAMR;
    if (lower == "lazuli" || lower == "ruby") return EX1_LAZULI;
    if (lower == "xtl" || lower == "tcl") return EX1_XTL;
    throw std::invalid_argument("unknown AST rewrite script language: " + lower);
}

struct Context {
    Limits limits;
    std::string input;
    std::optional<Term> proposal;
    std::size_t calls = 0;
    std::size_t bytes = 0;
    bool failed = false;

    void step() {
        if (failed) throw std::runtime_error("previous AST script callback failed");
        if (calls >= limits.steps)
            throw std::runtime_error("AST script callback step limit exceeded");
        ++calls;
    }
    void charge(std::size_t n) {
        if (n > max_wire_bytes || n > max_session_bytes - bytes)
            throw std::runtime_error("AST script transport byte limit exceeded");
        bytes += n;
    }
    std::string_view read(const ex1_value& v) {
        if (v.type != EX1_STRING || (!v.as.string.data && v.as.string.size))
            throw std::invalid_argument("expected AST wire string");
        charge(v.as.string.size);
        return {v.as.string.data ? v.as.string.data : "", v.as.string.size};
    }
    std::string wire(const Term& term) {
        auto result = print(term, limits);
        charge(result.size());
        return result;
    }
    Term decode(const ex1_value& v) {
        return parse(read(v), limits);
    }
};

template <typename F>
void callback(ex1_call* call, void* user, F&& f) noexcept {
    auto& context = *static_cast<Context*>(user);
    try {
        context.step();
        if (f(context) != EX1_OK) context.failed = true;
    } catch (const std::exception& e) {
        context.failed = true;
        ex1_fail(call, e.what());
    } catch (...) {
        context.failed = true;
        ex1_fail(call, "unknown AST script callback error");
    }
}
ex1_value string_value(std::string_view text) {
    ex1_value value{};
    value.type = EX1_STRING;
    value.as.string = {text.data(), text.size()};
    return value;
}
ex1_value bool_value(bool b) {
    ex1_value value{};
    value.type = EX1_BOOL;
    value.as.boolean = b ? 1 : 0;
    return value;
}

void input(ex1_call* call, void* user, const ex1_value*, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 0) throw std::invalid_argument("asdl.input takes no arguments");
        c.charge(c.input.size());
        auto result = string_value(c.input);
        return ex1_return(call, &result);
    });
}

void submit(ex1_call* call, void* user, const ex1_value* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1) throw std::invalid_argument("asdl.submit needs one AST term");
        if (c.proposal) throw std::invalid_argument("AST script may submit only once");
        auto term = c.decode(args[0]);
        // Canonical rendering also enforces aggregate/output limits.
        (void)c.wire(term);
        c.proposal = std::move(term);
        const auto result = bool_value(true);
        return ex1_return(call, &result);
    });
}

void is_list(ex1_call* call, void* user, const ex1_value* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1) throw std::invalid_argument("asdl.is_list needs one AST term");
        const auto result = bool_value(c.decode(args[0]).list);
        return ex1_return(call, &result);
    });
}

void atom(ex1_call* call, void* user, const ex1_value* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1) throw std::invalid_argument("asdl.atom needs one AST term");
        auto term = c.decode(args[0]);
        if (term.list) throw std::invalid_argument("expected an atom, not a list");
        c.charge(term.atom.size());
        const auto result = string_value(term.atom);
        return ex1_return(call, &result);
    });
}

void make_atom(ex1_call* call, void* user, const ex1_value* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1) throw std::invalid_argument("asdl.make_atom needs one string");
        Term term;
        term.atom = c.read(args[0]);
        auto wire = c.wire(term);
        // Reject values the common parser cannot faithfully round-trip.
        if (parse(wire, c.limits) != term)
            throw std::invalid_argument("unrepresentable AST atom");
        const auto result = string_value(wire);
        return ex1_return(call, &result);
    });
}

void children(ex1_call* call, void* user, const ex1_tree* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1) throw std::invalid_argument("asdl.children needs one AST term");
        auto term = c.decode(args[0].value);
        if (!term.list) throw std::invalid_argument("expected list for asdl.children");
        if (term.children.size() > max_list_items)
            throw std::runtime_error("AST script child list exceeds Extens1bl transport limit");
        std::vector<std::string> storage;
        storage.reserve(term.children.size());
        for (const auto& child : term.children) storage.push_back(c.wire(child));
        std::vector<ex1_tree> entries(storage.size());
        for (std::size_t i = 0; i < storage.size(); ++i)
            entries[i].value = string_value(storage[i]);
        ex1_tree result{};
        result.value.type = EX1_LIST;
        result.count = entries.size();
        result.items = entries.data();
        return ex1_return_tree(call, &result);
    });
}

void list(ex1_call* call, void* user, const ex1_tree* args, std::size_t n) {
    callback(call, user, [&](Context& c) {
        if (n != 1 || args[0].value.type != EX1_LIST ||
            args[0].count > max_list_items)
            throw std::invalid_argument("asdl.list needs one bounded list of AST terms");
        Term term;
        term.list = true;
        term.children.reserve(args[0].count);
        for (std::size_t i = 0; i < args[0].count; ++i)
            term.children.push_back(c.decode(args[0].items[i].value));
        auto wire = c.wire(term);
        const auto result = string_value(wire);
        return ex1_return(call, &result);
    });
}

void check(ex1_status status, std::string_view operation, const char* detail = nullptr) {
    if (status != EX1_OK) {
        std::string error = "AST script ";
        error += operation;
        error += ": ";
        error += ex1_status_name(status);
        if (detail && *detail) {
            error += ": ";
            error += detail;
        }
        throw std::runtime_error(error);
    }
}
} // namespace

bool script_available(std::string_view language) { return ex1_available(select_language(language)) != 0; }

Term script(const Term& root, std::string_view language, std::string_view source, Limits limits) {
    const auto selected = select_language(language);
    if (!ex1_available(selected))
        throw std::runtime_error("AST rewrite interpreter unavailable: " + std::string(language));
    if (source.empty() || source.size() > max_wire_bytes ||
        source.find('\0') != std::string_view::npos)
        throw std::invalid_argument("invalid AST rewrite script source");
    Context context{limits, print(root, limits), {}, 0, 0, false};
    context.charge(context.input.size());
    std::unique_ptr<ex1_registry, decltype(&ex1_registry_free)> registry{
        ex1_registry_new(), &ex1_registry_free};
    if (!registry) throw std::bad_alloc();
    static constexpr ex1_type text = EX1_STRING;
    const ex1_function functions[] = {
        {"asdl.input", nullptr, 0, EX1_STRING, input, &context},
        {"asdl.submit", &text, 1, EX1_BOOL, submit, &context},
        {"asdl.is_list", &text, 1, EX1_BOOL, is_list, &context},
        {"asdl.atom", &text, 1, EX1_STRING, atom, &context},
        {"asdl.make_atom", &text, 1, EX1_STRING, make_atom, &context}
    };
    for (const auto& f : functions) {
        const auto status = ex1_register(registry.get(), &f);
        check(status, "native registration", ex1_registry_error(registry.get()));
    }
    const ex1_tree_function trees[] = {
        {"asdl.children", "(string)->list<string>", children, &context},
        {"asdl.list", "(list<string>)->string", list, &context}
    };
    for (const auto& f : trees) {
        const auto status = ex1_register_tree(registry.get(), &f);
        check(status, "native tree registration", ex1_registry_error(registry.get()));
    }
    ex1_session* handle = nullptr;
    check(ex1_open(registry.get(), selected, &handle), "session open");
    std::unique_ptr<ex1_session, decltype(&ex1_close)> session{handle, &ex1_close};
    ex1_value result{};
    const auto status = ex1_eval(session.get(), source.data(), source.size(), &result);
    check(status, "evaluation", ex1_error(session.get()));
    if (context.failed)
        throw std::runtime_error("AST script had a failed native callback");
    if (!context.proposal)
        throw std::runtime_error("AST rewrite script must submit exactly one replacement");
    return std::move(*context.proposal);
}
} // namespace asdl::rewrite
