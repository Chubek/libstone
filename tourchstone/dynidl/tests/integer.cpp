#include <dynidl/integer.hpp>
#include <cassert>
#include <iostream>
using namespace tourchstone::dynidl;
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    auto lib = Library::load(argv[1], true);
    auto bind = [&](const char* name) {
        auto sig = integer_signature(lib.interface().function(name), lib.interface().data().at("target"));
        if (!sig) throw Error(std::string("missing integer signature: ") + name);
        return IntegerFunction(lib, name, *sig);
    };
    auto test = [&](const char* name, std::initializer_list<std::int64_t> args, std::int64_t expected) {
        if (bind(name)(args) != expected) throw Error(std::string("wrong integer result: ") + name);
    };
    auto reject = [&](const char* name, std::initializer_list<std::int64_t> args) {
        try { bind(name)(args); } catch (const Error&) { return; }
        throw Error(std::string("accepted invalid integer call: ") + name);
    };
    test("narrow", {-128}, -128);
    test("small", {65535}, 65535);
    test("mixed", {-1,2,-3,4,5,6,7,8}, 28);
    test("identity", {INT64_MIN}, INT64_MIN);
    test("identity", {INT64_MAX}, INT64_MAX);
    test("boolean", {1}, 1);
    test("boolean", {0}, 0);
    if (bind("reset")({}).has_value()) throw Error("void returned an integer");
    reject("narrow", {128}); reject("small", {-1}); reject("huge", {});
    reject("boolean", {2}); reject("identity", {}); reject("pointer", {0});
    std::cout << "DynIDL checked integer calls passed\n";
}
