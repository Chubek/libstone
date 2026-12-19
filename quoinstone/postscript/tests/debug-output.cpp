#include <postscript/operator.hpp>
#include <postscript/session.hpp>
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <string>

namespace {
using namespace quoinstone::postscript;
using namespace std::string_literals;

int inventory() {
    Session session;
    std::string name;
    while (std::getline(std::cin, name)) {
        std::string hex = "<";
        for (unsigned char byte : name) {
            constexpr char digits[] = "0123456789abcdef";
            hex += digits[byte >> 4];
            hex += digits[byte & 15];
        }
        hex += ">";
        const auto result = session.evaluate("clear " + hex + " cvn dup where"
            " { pop load type } { pop /absent } ifelse cvlit");
        if (!result.error.empty() || !result.stdout_bytes.empty() || result.stack.empty() ||
            result.stack.front() != '/') {
            std::cerr << "lookup failed for " << name << ": " << result.error << '\n';
            return 1;
        }
        std::cout << name << '\t' << (builtin_operator_catalog().find(name) ? "yes" : "no")
                  << '\t' << result.stack.substr(1) << '\n';
    }
    return 0;
}

void check(Session& session, const std::string& program, const std::string& output,
           const std::string& stack = {}, const std::string& error = {}) {
    const auto result = session.evaluate("clear " + program);
    assert(result.error == error && result.stack == stack && result.stdout_bytes == output);
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--inventory") return inventory();
    assert(argc == 1);
    for (const auto* name : {"=", "==", "stack", "pstack"}) {
        const auto* entry = builtin_operator_catalog().find(name);
        assert(entry && entry->stack_effects.size() == 1);
    }
    Session session;
    check(session, R"(false /a = /b cvx = (a\000\377) = /add load cvlit = 1.5 = true = null = [] =)",
          "a\nb\na\0\xff\nadd\n1.5\ntrue\n--nostringval--\n--nostringval--\n"s, "false");
    check(session, R"(false /a == /b cvx == (a\000\377\(\)\\) == /add load == mark == null == 0 dict ==)",
          "/a\nb\n(a\\000\\377\\(\\)\\\\)\n--add--\n-mark-\nnull\n-dict-\n", "false");
    check(session, "true setpacking {2 false} == [3 [(x) noaccess] []] == (secret) executeonly ==",
          "{2 false}\n[3 [-string-] []]\n-string-\n");
    check(session, "1 array dup dup 0 exch put ==", "[-array-]\n");
    check(session, "1 /x false stack pstack", "false\nx\n1\nfalse\n/x\n1\n", "1 /x false");
    check(session, "stack pstack", "");
    check(session, "=", "", "", "stackunderflow");
    check(session, "==", "", "", "stackunderflow");
    check(session, "7 (secret) noaccess =", "", "7 --nostringval--", "invalidaccess");
    check(session, "(secret) noaccess 8 stack", "8\n", "--nostringval-- 8", "invalidaccess");

    Session full({2});
    auto result = full.evaluate("false /x pstack stack");
    assert(result.error.empty() && result.stack == "false /x");
    assert(result.stdout_bytes == "/x\nfalse\nx\nfalse\n");
    result = full.evaluate("== =");
    assert(result.error.empty() && result.stack.empty() && result.stdout_bytes == "/x\nfalse\n");

    OperatorRegistry operators;
    operators.add(R"(
{!PSCommand#apply:"fillstdout"}
{!PSStack:" -> "}
local function apply(vm)
  return vm.streams.write(vm.stdout(), string.rep("x", 1048576 - 16))
end
return {name = "fillstdout", apply = apply}
)");
    Session bounded({1024, &operators});
    result = bounded.evaluate("fillstdout (0123456789abcdef) ==");
    assert(result.error == "limitcheck" && result.stack == "(0123456789abcdef)");
    assert(result.stdout_bytes == std::string(1048576 - 16, 'x'));
}
