#include <catch2/catch_test_macros.hpp>
#include "chomsky3/chomsky3.h"

#include <memory>

#ifdef CHOMSKY3_HAS_JIT
#include "sljitLir.h"
#endif

TEST_CASE("JIT compilation", "[jit]") {
#ifdef CHOMSKY3_HAS_JIT
    if (!chomsky3_jit_available()) {
        SKIP("JIT is unavailable on this platform");
    }

    using Compiler = std::unique_ptr<sljit_compiler, decltype(&sljit_free_compiler)>;
    Compiler compiler(sljit_create_compiler(nullptr), sljit_free_compiler);
    REQUIRE(compiler);

    SECTION("Create and free JIT compiler") {
        CHECK(sljit_get_compiler_error(compiler.get()) == SLJIT_SUCCESS);
    }

    SECTION("Generate simple code") {
        REQUIRE(sljit_emit_enter(compiler.get(), 0, SLJIT_ARGS0(W), 1, 0, 0) == SLJIT_SUCCESS);
        REQUIRE(sljit_emit_return(compiler.get(), SLJIT_MOV, SLJIT_IMM, 42) == SLJIT_SUCCESS);

        auto free_code = [](void *code) { sljit_free_code(code, nullptr); };
        std::unique_ptr<void, decltype(free_code)> code(
            sljit_generate_code(compiler.get(), 0, nullptr), free_code);
        REQUIRE(code);
        const auto function = reinterpret_cast<sljit_sw (*)()>(code.get());
        CHECK(function() == 42);
    }

    SECTION("Compile and execute a regex through the public JIT target") {
        using Pattern = std::unique_ptr<chomsky3_pattern_t, decltype(&chomsky3_pattern_free)>;
        chomsky3_error_t error = CHOMSKY3_OK;
        Pattern pattern(chomsky3_compile(nullptr, "^test input$", CHOMSKY3_TARGET_JIT,
                                         CHOMSKY3_FLAG_NONE, &error),
                        chomsky3_pattern_free);
        REQUIRE(error == CHOMSKY3_OK);
        REQUIRE(pattern);
        CHECK(chomsky3_exec(pattern.get(), "test input", 10, nullptr));
        CHECK_FALSE(chomsky3_exec(pattern.get(), "test", 4, nullptr));
    }
#else
    SKIP("JIT not enabled");
#endif
}
