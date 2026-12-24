#include <moonpie/codegen/xbyak_engine.hpp>
#include <moonpie/parser/pegtl_parser.hpp>
#include <moonpie/stencils/loader.hpp>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

int main() {
    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = 42");
        auto image = engine.compile_image(*ast);

        assert(!image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_number() == 42.0);
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = \"native\"");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_string() == "native");
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local seed = 7\nlocal result = seed");
        auto image = engine.compile_image(*ast);
        assert(!image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_number() == 7.0);
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = 20 + 22");
        auto image = engine.compile_image(*ast);

        assert(!image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_number() == 42.0);
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = 10 - 3 * 2");
        auto image = engine.compile_image(*ast);

        assert(!image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_number() == 4.0);
        assert(image.machine_code.size() > 5);
    }

    {
        moonpie::codegen::NativeImage image;
        image.constant_value = moonpie::runtime::LuaValue::make_string("cache");
        image.machine_code = {0xde, 0xad, 0xbe, 0xef};
        image.used_stencil_symbols = {"moonpie_stencil_fast_add"};

        const auto bytes = image.serialize();
        const auto restored = moonpie::codegen::NativeImage::deserialize(bytes);

        assert(restored.constant_value.as_string() == "cache");
        assert(restored.machine_code == image.machine_code);
        assert(restored.used_stencil_symbols.size() == 1);
        assert(restored.used_stencil_symbols.front() == "moonpie_stencil_fast_add");
    }

    {
        moonpie::codegen::NativeImage image;
        image.constant_value = moonpie::runtime::LuaValue::make_boolean(true);

        const auto bytes = image.serialize();
        const auto restored = moonpie::codegen::NativeImage::deserialize(bytes);

        assert(restored.constant_value.as_boolean());
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = not nil");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_boolean());
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = (2 + 2 == 4) and (nil ~= false)");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_boolean());
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = (2 < 3) and (\"a\" <= \"b\")");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_boolean());
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = nil or \"fallback\"");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_string() == "fallback");
    }

    {
        moonpie::codegen::XbyakEngine engine;
        auto ast = moonpie::parser::parse("local result = 7 or 8");
        auto image = engine.compile_image(*ast);

        assert(image.machine_code.empty());
        auto result = engine.execute_image(image);
        assert(result.as_number() == 7.0);
    }


    {
        const auto names = moonpie::stencils::builtin_stencil_symbols();
        assert(names.size() == 10);
        assert(names[0] == "moonpie_stencil_fast_add");
        assert(names[9] == "moonpie_stencil_process_run");
    }

    return 0;
}
