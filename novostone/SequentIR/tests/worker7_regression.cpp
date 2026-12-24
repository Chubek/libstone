#include "sequentir/ir.hpp"
#include <cstdint>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace sequentir;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class F> static void rejects(F f, const std::string& fragment) {
    try { f(); } catch (const std::exception& e) {
        check(std::string(e.what()).find(fragment) != std::string::npos, e.what());
        return;
    }
    throw std::runtime_error("expected rejection: " + fragment);
}

int main() {
    try {
        const std::string source = R"(# comment
sequent 1
extern foreign bool native pkg.mod callback u32
func f u32
join entry x:u32
cut acquire x -> token:lin:u32
cut lt x 10 -> cond:bool
branch cond yes token | no token
join yes y:lin:u32
cut release y -> v:u32
return v
join no z:lin:u32
cut release z -> w:u32
cut add w 4294967295 -> result:u32
return result
end
func callback bool
join entry x:u32
cut call.foreign x -> result:bool
return result
end
)";
        auto p = parse(source);
        auto canonical = serialize(p);
        check(serialize(parse(canonical)) == canonical, "roundtrip not stable");
        check(canonical.find("# comment") == std::string::npos, "comment persisted");
        check(evaluate(p, "f", {9}) == 9, "true edge");
        check(evaluate(p, "f", {10}) == 9, "false edge/wrapping");
        check(evaluate(p, "callback", {3}, 2,
            [](const External& ext, const std::vector<std::uint32_t>& args) {
                check(ext.name == "foreign" && args.at(0) == 3, "foreign arguments");
                return 1u;
            }) == 1, "foreign return");
        rejects([&] { evaluate(p, "callback", {3}); }, "no interpreter binding");
        rejects([&] { evaluate(p, "callback", {3}, 2,
            [](const External&, const std::vector<std::uint32_t>&) { return 2u; }); },
            "invalid bool");
        rejects([&] { evaluate(p, "callback", {3}, 1); }, "fuel exhausted");
        rejects([&] { evaluate(p, "f", {}); }, "arity mismatch");
        rejects([&] { evaluate(p, "missing", {}); }, "unknown function");
        auto boolarg = parse("sequent 1\nfunc f bool\njoin e x:bool\nreturn x\nend\n");
        check(evaluate(boolarg, "f", {1}, 1) == 1, "one join needs one fuel");
        rejects([&] { evaluate(boolarg, "f", {2}); }, "invalid bool argument");
        rejects([&] { evaluate(boolarg, "f", {1}, 0); }, "fuel exhausted");
        auto swap = parse("sequent 1\nfunc f u32\njoin e a:u32 b:u32\njump done b a\n"
                          "join done x:u32 y:u32\ncut sub x y -> r:u32\nreturn r\nend\n");
        check(evaluate(swap, "f", {3, 10}, 3) == 7, "parallel edge values");
        rejects([&] { evaluate(swap, "f", {3, 10}, 2); }, "fuel exhausted");
        auto shift = parse("sequent 1\nfunc f u32\njoin e\n"
                           "cut shl 1 32 -> x:u32\nreturn x\nend\n");
        check(evaluate(shift, "f", {}) == 1, "masked shift");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e\nreturn 0\n"
                           "join dead\nreturn nope\nend\n"); }, "undefined");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e x:lin:u32\nreturn 0\nend\n"); },
                "unconsumed linear");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e x:aff:u32\n"
                           "cut release x -> a:u32\ncut release x -> b:u32\nreturn a\nend\n"); },
                "already consumed");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e\nreturn 4294967296\nend\n"); },
                "invalid u32 literal");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e\nbranch true e\nend\n"); },
                "branch CONDITION");
        rejects([] { parse("sequent 1\nfunc f u32\njoin e\nreturn 0\n"); }, "incomplete");
        constexpr std::size_t text_limit = 8 * 1024 * 1024;
        const auto bool_text = serialize(boolarg);
        const std::string end_line = "end";
        std::string padded = bool_text.substr(0, bool_text.size() - end_line.size() - 1);
        padded += '#';
        padded.resize(text_limit - end_line.size() - 2, 'x');
        padded += "\r\n" + end_line;
        check(padded.size() == text_limit, "unterminated boundary fixture");
        check(serialize(parse(padded)) == bool_text, "exact limit without final newline");
        padded += '\n';
        rejects([&] { parse(padded); }, "input exceeds 8 MiB");
        padded.erase(padded.find('#') + 1, 1);
        check(serialize(parse(padded)) == bool_text, "exact limit with final newline");

        std::istringstream long_line(std::string(text_limit, ' ') + "overlong");
        rejects([&] { deserialize(long_line); }, "input exceeds 8 MiB");
        check(long_line.peek() == 'o', "stream consumed bytes beyond the input limit");

        auto boundary = boolarg;
        auto& name = boundary.functions[0].name;
        name.resize(name.size() + text_limit - bool_text.size(), 'a');
        auto boundary_text = serialize(boundary);
        check(boundary_text.size() == text_limit, "exact limit serialized size");
        check(serialize(parse(boundary_text)) == boundary_text, "exact limit roundtrip");
        name += 'a';
        verify(boundary);
        rejects([&] { serialize(boundary); }, "output exceeds 8 MiB");

        boundary_text.pop_back();
        boundary_text.insert(boundary_text.find("func ") + 5, 1, 'a');
        auto unterminated = parse(boundary_text);
        rejects([&] { serialize(unterminated); }, "output exceeds 8 MiB");
        std::cout << "worker7 regressions passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "worker7 regression failure: " << e.what() << '\n';
        return 1;
    }
}
