#include <postscript/operator.hpp>
#include <postscript/session.hpp>
#include "../src/operator_internal.hpp"
#undef NDEBUG
#include <cassert>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <utility>

namespace ps = quoinstone::postscript;

namespace {

std::string module(std::string_view name, std::string_view effect = "obj -> obj obj") {
    return "{!PSCommand#apply:\"" + std::string(name) + "\"}\n"
           "{!PSStack:\"" + std::string(effect) + "\"}\n"
           "local function apply(vm)\n"
           "  local n = #vm.stack\n"
           "  if n == 0 then return nil, 'stackunderflow' end\n"
           "  if n >= vm.limit then return nil, 'stackoverflow' end\n"
           "  vm.stack[n + 1] = vm.stack[n]\n"
           "  return true\n"
           "end\n"
           "return {name = \"" + std::string(name) + "\", apply = apply}\n";
}

template<class Fn>
void expect_rejected(Fn&& fn) {
    try {
        fn();
        assert(false && "invalid operator was accepted");
    } catch (const std::invalid_argument&) {
    }
}

} // namespace

int main(int argc, char** argv) {
    ps::OperatorRegistry registry;
    std::string temporary = module("shop-dup");
    registry.add(temporary);
    temporary.clear();
    auto snapshot = registry.catalog();
    registry.add(module("shape-dup"));
    registry.add(module("Shop-dup"));

    assert(snapshot.entries().size() == 1);
    assert(snapshot.find("shop-dup")->stack_effects == std::vector<std::string>{"obj -> obj obj"});
    assert(!snapshot.find("shape-dup"));
    auto catalog = registry.catalog();
    auto matches = catalog.complete("sh");
    assert(matches.size() == 2 && matches[0].name == "shape-dup" && matches[1].name == "shop-dup");
    assert(catalog.complete("").front().name == "Shop-dup");
    assert(catalog.complete("unmatched").empty());
    const auto& builtin_catalog = ps::builtin_operator_catalog();
    assert(builtin_catalog.find("[") && builtin_catalog.find(">>"));
    assert(builtin_catalog.find("dup")->stack_effects == std::vector<std::string>{"obj -> obj obj"});

    expect_rejected([&] { registry.add(module("shop-dup")); });
    expect_rejected([&] { registry.add(module("bad name")); });
    expect_rejected([&] { registry.add(module(std::string(128, 'x'))); });
    expect_rejected([&] { registry.add(module("16#FF")); });
    expect_rejected([&] { registry.add(module("-1.5e2")); });
    expect_rejected([&] { registry.add(module("systemdict")); });
    expect_rejected([&] { registry.add(module("left", "missing arrow")); });
    expect_rejected([&] { registry.add(module("left", "int -> int -> int")); });
    expect_rejected([&] { registry.add(module("left", "int\\n-> int")); });
    expect_rejected([&] {
        registry.add("{!PSCommand#apply:\"left\"}\n" + module("left"));
    });
    expect_rejected([&] {
        registry.add("{!PSStack:\" obj  ->obj obj \"}\n" + module("left"));
    });
    expect_rejected([&] {
        registry.add("{!PSStack:\"different -> effect\"}\nlocal other = true\n" + module("left"));
    });
    expect_rejected([&] {
        registry.add("{!PSCommand#apply:\"left\"}\n{!PSStack:\"->\"}\n"
                     "local function apply(vm) return true end\n"
                     "return {name = 'other', apply = apply}");
    });
    expect_rejected([&] {
        registry.add("{!PSCommand#apply:\"left\"}\n{!PSStack:\"->\"}\n"
                     "local function apply(vm) return true end\n"
                     "return {name = 'left', apply = function() end}");
    });
    expect_rejected([&] {
        registry.add("{!PSCommand#apply:\"left\"}\n{!PSStack:\"->\"}\n"
                     "local function apply(vm) return true end\n"
                     "apply = 3\nreturn {name = 'left', apply = apply}");
    });
    expect_rejected([&] {
        registry.add("{!PSCommand#apply:\"left\"}\n"
                     "local function apply(vm) return true end\n"
                     "return {name = 'left', apply = apply}");
    });
    expect_rejected([&] { registry.add(module("left") + "local after = true"); });
    expect_rejected([&] { registry.add("local init = ...\n" + module("left")); });
    assert(registry.catalog().entries().size() == 3);
    assert(ps::detail::parse_operator(module(std::string(127, 'x'))).name.size() == 127);

    auto overloaded = ps::detail::parse_operator("{!PSStack:\"number -> number number\"}\n" +
                                                 module("shop-dup"));
    assert((overloaded.stack_effects ==
            std::vector<std::string>{"number -> number number", "obj -> obj obj"}));
    auto quoted = ps::detail::parse_operator(module("\\\""));
    assert(quoted.name == "\"");
    std::string code;
    ps::detail::append_operator_registration(code, quoted.name, module("\\\""));
    assert(code.find(R"(vm.register("\034",)") == 0);

    std::vector<ps::OperatorInfo> builtins;
    for (int i = 1; i < argc; ++i) {
        std::ifstream input(argv[i], std::ios::binary);
        assert(input);
        const std::string text{std::istreambuf_iterator<char>(input), {}};
        builtins.push_back(ps::detail::parse_operator(text));
    }
    if (argc > 1)
        assert(ps::detail::make_operator_catalog(std::move(builtins)).entries().size() ==
               builtin_catalog.entries().size());
    ps::OperatorRegistry conflicting = registry;
    conflicting.add(module("dup"));
    const auto old_code = code;
    expect_rejected([&] {
        ps::detail::append_operator_registrations(code, conflicting, builtin_catalog);
    });
    assert(code == old_code);
    expect_rejected([&] { (void)ps::detail::make_operator_catalog({overloaded, overloaded}); });

    ps::detail::append_operator_registrations(code, registry, {});
    assert(code.find(R"(vm.register("\115\104\111\112\045\100\117\112",)") != std::string::npos);

    std::unique_ptr<ps::Session> session;
    {
        ps::OperatorRegistry host;
        host.add(module("shop-dup"));
        host.add(module("\\\""));
        ps::SessionOptions options;
        options.stack_limit = 2;
        options.operators = &host;
        session = std::make_unique<ps::Session>(options);
    }
    assert(ps::evaluate("shop-dup").error == "undefined");
    const auto underflow = session->evaluate("shop-dup");
    assert(underflow.error == "stackunderflow" && underflow.stack.empty());
    assert(session->evaluate("/copy-top /shop-dup load def").error.empty());
    assert(session->evaluate("/shop-dup {pop} def").error.empty());
    const auto bound = session->evaluate("false copy-top");
    assert(bound.error.empty() && bound.stack == "false false");
    const auto overflow = session->evaluate("copy-top");
    assert(overflow.error == "stackoverflow" && overflow.stack == "false false");
    session->reset();
    const auto reset = session->evaluate("null shop-dup");
    assert(reset.error.empty() && reset.stack == "null null");
    const auto punctuation = session->evaluate("clear false \"");
    assert(punctuation.error.empty() && punctuation.stack == "false false");

    ps::SessionOptions options;
    options.operators = &conflicting;
    expect_rejected([&] { ps::Session conflict(options); });
}
