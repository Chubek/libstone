#include "xtl_document.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using quoinstone::document::ScriptContext;
using quoinstone::integrations::evaluate_xtl_document;
using Call = std::pair<std::string, ScriptContext::Arguments>;

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
}

void test() {
    std::vector<Call> calls;
    ScriptContext tex([&calls](std::string_view operation, const ScriptContext::Arguments& args) {
        calls.emplace_back(operation, args);
        if (operation == "get_count") {
            if (args.empty())
                throw std::invalid_argument("count requires a register");
            return std::string("-12");
        }
        if (operation == "input")
            return std::string("a\0b", 3);
        if (operation == "expand")
            return std::string("expanded text");
        return std::string{};
    });

    check(evaluate_xtl_document({}, tex).empty(), "empty chunk");
    check(evaluate_xtl_document("package require tex 1.0", tex) == "1.0", "tex package");
    check(evaluate_xtl_document("set word {generated text}", tex) == "generated text",
          "last command result");
    check(evaluate_xtl_document("info exists word", tex) == "0", "fresh interpreter");
    check(evaluate_xtl_document("return [expr {[tex::get_count 1] + 1}]; error unreachable", tex)
              == "-11",
          "explicit return and register arithmetic");
    check(evaluate_xtl_document(R"(
tex::emit {\textbf{Mā}}
tex print {data [is] $literal}
tex::sprint {more data}
tex set_count 17 42
tex emit [tex::expand {\title}]
tex::define title {a heading}
tex set_typography fontsize 12
tex define_package demo {demo body}
tex::define_class paper 11 letter
tex use_package demo
tex::use_class paper
return [tex::input test]
)", tex) == std::string("a\0b", 3), "length-delimited host result");
    check(calls == std::vector<Call>{
        {"get_count", {"1"}},
        {"emit", {R"(\textbf{Mā})"}},
        {"emit", {"data [is] $literal"}},
        {"emit", {"more data"}},
        {"set_count", {"17", "42"}},
        {"expand", {R"(\title)"}},
        {"emit", {"expanded text"}},
        {"define", {"title", "a heading"}},
        {"set_typography", {"fontsize", "12"}},
        {"define_package", {"demo", "demo body"}},
        {"define_class", {"paper", "11", "letter"}},
        {"use_package", {"demo"}},
        {"use_class", {"paper"}},
        {"input", {"test"}},
    }, "registered commands and arguments");
    check(evaluate_xtl_document("catch {tex::get_count} result; set result", tex) ==
              "count requires a register",
          "host exceptions become catchable errors");
    check(evaluate_xtl_document("catch {tex typo} result; set result", tex) ==
              "unknown tex operation \"typo\"",
          "unknown dispatcher operation");

    bool failed = false;
    try {
        (void)evaluate_xtl_document("set number 7\nreturn -code error broken", tex);
    } catch (const std::runtime_error& error) {
        failed = std::string_view(error.what()).find("Xtl line 2: broken") != std::string_view::npos;
    }
    check(failed, "top-level error includes its line and result");
}

} // namespace

int main() {
    try {
        test();
    } catch (const std::runtime_error& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
