#include "MLVM/optimization/pgo_pipeline.h"

#include "MLVM/ir/compiler_detail.hpp"

#include <cstdlib>
#include <iostream>
#include <utility>

namespace {

using namespace mlvm::ilkern::detail;

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(1);
    }
}

Value function(bool unsupported_instruction)
{
    auto params = array();
    push(params.get(), string("%arg"));
    auto body = array();
    if (unsupported_instruction) {
        auto instruction = object();
        put(instruction.get(), "op", string("unsupported"));
        push(body.get(), std::move(instruction));
    }
    auto terminator = object();
    put(terminator.get(), "op", string("ret"));
    put(terminator.get(), "value", integer(42));
    auto entry = object();
    put(entry.get(), "name", string("entry"));
    put(entry.get(), "successors", array());
    put(entry.get(), "instructions", std::move(body));
    put(entry.get(), "terminator", std::move(terminator));
    auto blocks = array();
    push(blocks.get(), std::move(entry));
    auto input = object();
    put(input.get(), "name", string("constant"));
    put(input.get(), "params", std::move(params));
    put(input.get(), "entry", string("entry"));
    put(input.get(), "blocks", std::move(blocks));
    return input;
}

Value profile()
{
    auto successors = object();
    put(successors.get(), "entry", array());
    auto record = object();
    put(record.get(), "version", integer(1));
    put(record.get(), "function", string("constant"));
    put(record.get(), "entry", string("entry"));
    put(record.get(), "successors", std::move(successors));
    put(record.get(), "edges", array());
    return record;
}

void expect_error(const Value &result, std::string_view stage, std::string_view code = {})
{
    const auto *value = get(result.get(), "value");
    const auto diagnostics = items(get(result.get(), "diagnostics"));
    check(text(get(result.get(), "status")) == "error" &&
              text(get(result.get(), "stage")) == stage &&
              value && value->kind == MLVM_K_NULL && !diagnostics.empty(),
          "pipeline error did not preserve the stage and diagnostic");
    if (!code.empty())
        check(text(get(diagnostics.front(), "code")) == code, "unexpected error code");
}

} // namespace

int main()
{
    const auto counts = profile();
    const auto input = function(false);
    const auto unsupported = function(true);
    expect_error(owned(mlvm_pgo_compile_amd64(nullptr, counts.get())), "place", "invalid-cfg");
    expect_error(owned(mlvm_pgo_compile_amd64(input.get(), nullptr)), "place", "invalid-profile");
    expect_error(owned(mlvm_pgo_compile_amd64(unsupported.get(), counts.get())), "lower");

    const auto result = owned(mlvm_pgo_compile_amd64(input.get(), counts.get()));
#ifdef MLVM_HAVE_SANDSTONE
    const auto *value = get(result.get(), "value");
    const auto *placement = get(value, "placement");
    const auto *changed = get(placement, "changed");
    check(text(get(result.get(), "status")) == "ok" && changed &&
              changed->kind == MLVM_K_BOOL && !changed->as.boolean,
          "single-block profile changed placement or failed to compile");
    const auto *artifact = get(value, "object");
    check(text(get(artifact, "hex")).starts_with("7f454c46"),
          "profile compilation did not emit an ELF image");
#else
    expect_error(result, "assemble", "unimplemented-operation");
#endif
}
