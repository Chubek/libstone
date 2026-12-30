#include <kerncc/kerncc.hpp>
#include <cassert>
#include <iostream>

using namespace millstone::kerncc;

int main() {
    Compiler c;
    auto compile = [&](const char* text) { return c.compile({"test", "test.h", text}); };
    auto plain = compile("int f(int x); int f(int x) { return x; }");
    assert(plain.exports.size() == 1 && plain.exports[0].definition &&
           plain.exports[0].call_abi == "c-default");
    auto attributed = compile("__attribute__((visibility(\"default\"))) int f(int x); "
                              "int f(int x) { return x; }");
    assert(attributed.exports.size() == 1 && attributed.exports[0].definition &&
           attributed.exports[0].call_abi == "unknown");
    auto later = compile("int f(int x) { return x; } "
                         "__attribute__((visibility(\"default\"))) int f(int x);");
    assert(later.exports.size() == 1 && later.exports[0].definition &&
           later.exports[0].call_abi == "unknown");
    bool rejected = false;
    try { (void)compile("int f(int x) __asm__(\"other_symbol\");"); }
    catch (const Error& e) {
        rejected = std::string(e.what()).find("assembler symbol") != std::string::npos;
    }
    assert(rejected);
    std::cout << "export frontend regression checks passed\n";
}
