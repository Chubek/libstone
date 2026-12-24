#include <moonpie/parser/pegtl_parser.hpp>
#include <moonpie/runtime/vm.hpp>
#include <cassert>
#include <string>

int main() {
    {
        auto ast = moonpie::parser::parse("local count = 42");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);

        assert(vm.environment().contains("count"));
        assert(vm.environment().get("count").as_number() == 42.0);
        assert(vm.stack().size() == 1);
    }

    {
        auto ast = moonpie::parser::parse("local greeting = \"hello\"");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);

        assert(vm.environment().contains("greeting"));
        assert(vm.environment().get("greeting").as_string() == "hello");
    }

    {
        auto ast = moonpie::parser::parse("local first = 7\nlocal second = first");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);

        assert(vm.environment().contains("first"));
        assert(vm.environment().contains("second"));
        assert(vm.environment().get("second").as_number() == 7.0);
        assert(vm.stack().size() == 2);
    }

    {
        bool threw = false;
        auto ast = moonpie::parser::parse("local second = first");
        moonpie::runtime::LuaVM vm;
        try {
            vm.execute(*ast);
        } catch (const moonpie::runtime::RuntimeError&) {
            threw = true;
        }
        assert(threw);
    }

    {
        auto ast = moonpie::parser::parse("local total = 20 + 22");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);
        assert(vm.environment().get("total").as_number() == 42.0);
    }

    {
        auto ast = moonpie::parser::parse("local text = \"moon\" + \"pie\"");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);
        assert(vm.environment().get("text").as_string() == "moonpie");
    }

    {
        auto ast = moonpie::parser::parse("local absent = nil\nlocal enabled = not absent\nlocal disabled = not true");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);

        assert(vm.environment().get("absent").is_nil());
        assert(vm.environment().get("enabled").as_boolean());
        assert(!vm.environment().get("disabled").as_boolean());
    }

    {
        auto ast = moonpie::parser::parse(
            "local same = 4 == 4\n"
            "local different = \"a\" ~= \"b\"\n"
            "local visible = true and not nil\n"
            "local fallback = nil or false\n");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);

        assert(vm.environment().get("same").as_boolean());
        assert(vm.environment().get("different").as_boolean());
        assert(vm.environment().get("visible").as_boolean());
        assert(!vm.environment().get("fallback").as_boolean());
    }

    {
        auto ast = moonpie::parser::parse(
            "local lower = 2 < 3\n"
            "local ordered = \"ant\" < \"bee\"\n"
            "local capped = 5 >= 5\n");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);
        assert(vm.environment().get("lower").as_boolean());
        assert(vm.environment().get("ordered").as_boolean());
        assert(vm.environment().get("capped").as_boolean());
    }

    {
        auto ast = moonpie::parser::parse(
            "local keep_left = nil or \"fallback\"\n"
            "local keep_truthy = 7 or 8\n"
            "local keep_right = true and \"value\"\n"
            "local keep_false = false and 99\n");
        moonpie::runtime::LuaVM vm;
        vm.execute(*ast);
        assert(vm.environment().get("keep_left").as_string() == "fallback");
        assert(vm.environment().get("keep_truthy").as_number() == 7.0);
        assert(vm.environment().get("keep_right").as_string() == "value");
        assert(!vm.environment().get("keep_false").as_boolean());
    }

    return 0;
}
