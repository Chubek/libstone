#include "MLVM/backend/native.h"
#include "MLVM/backend/detail.hpp"

#include <cstdlib>
#include <iostream>

using namespace mlvm::bekern::detail;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static Value run(const char *kernel, const char *operation, const mlvm_k_value *payload)
{
    auto options = object();
    put(options.get(), "operation", string(operation));
    return owned(mlvm_bekern_run(kernel, payload, options.get()));
}

static const mlvm_k_value *value(const Value &envelope)
{
    const auto *r = get(envelope.get(), "result");
    check(text(get(r, "status")) == "ok", "operation failed");
    return get(r, "value");
}

int main()
{
    auto payload = object();
    put(payload.get(), "abi", string("amd64-sysv"));
    auto args = array();
    for (int i = 0; i < 9; ++i) {
        auto arg = object();
        put(arg.get(), "name", string("i" + std::to_string(i)));
        put(arg.get(), "type", string("i64"));
        push(args.get(), std::move(arg));
        auto fp = object();
        put(fp.get(), "name", string("f" + std::to_string(i)));
        put(fp.get(), "type", string("f64"));
        push(args.get(), std::move(fp));
    }
    put(payload.get(), "args", std::move(args));
    auto result = run("bekern.codegen.calling_convention", "assign_args", payload.get());
    const auto *v = value(result);
    const auto *locations = get(v, "locations");
    check(text(get(locations, "i0")) == "rdi" && text(get(locations, "i5")) == "r9" &&
          text(get(locations, "f7")) == "xmm7", "register assignment");
    check(get(get(locations, "i6"), "stack_offset")->as.integer == 0 &&
          get(get(locations, "i7"), "stack_offset")->as.integer == 8 &&
          get(get(locations, "f8"), "stack_offset")->as.integer == 24,
          "stack assignment");

    put(payload.get(), "frame_size", integer(32));
    auto prologue = run("bekern.codegen.emission", "emit_prologue", payload.get());
    auto lines = items(get(value(prologue), "instructions"));
    check(lines.size() == 3 && text(get(lines[2], "text")) == "sub rsp, 32",
          "prologue");
    auto epilogue = run("bekern.codegen.emission", "emit_epilogue", payload.get());
    lines = items(get(value(epilogue), "instructions"));
    check(lines.size() == 3 && text(get(lines[2], "text")) == "ret", "epilogue");
    put(payload.get(), "frame_size", integer(8));
    auto invalid = run("bekern.codegen.emission", "emit_prologue", payload.get());
    check(text(get(get(invalid.get(), "result"), "status")) == "error", "unaligned frame accepted");
    auto call = run("bekern.codegen.calling_convention", "lower_call", payload.get());
    check(text(get(get(call.get(), "result"), "status")) == "error", "placeholder call accepted");
}
