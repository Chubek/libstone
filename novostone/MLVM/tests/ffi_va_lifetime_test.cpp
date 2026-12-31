#include "MLVM/ir/compiler.h"
#include "../ffi/service_records.hpp"

#include <cassert>
#include <cstdarg>
#include <cstring>

using namespace mlvm::ilkern::detail;
using namespace mlvm::ilkern::detail::records;

#if defined(__linux__) && defined(__x86_64__)
struct NativeList {
    unsigned gp_offset;
    unsigned fp_offset;
    void *overflow;
    void *registers;
};

struct NativeSnapshot {
    NativeList list;
    std::vector<unsigned char> registers, overflow;
};

__attribute__((noinline)) void capture(NativeSnapshot *snapshot, int marker, ...)
{
    (void)marker;
    va_list arguments;
    va_start(arguments, marker);
    static_assert(sizeof(arguments) == sizeof(snapshot->list));
    std::memcpy(&snapshot->list, arguments, sizeof(snapshot->list));
    // The prologue may not initialize unused save slots, so compare only
    // individual slots that contain an explicitly supplied value below.
    snapshot->registers.resize(176);
    snapshot->overflow.resize(32);
    std::memcpy(snapshot->registers.data(), snapshot->list.registers, 176);
    std::memcpy(snapshot->overflow.data(), snapshot->list.overflow, 32);
    va_end(arguments);
}

Value argument(std::string_view type, Value value)
{
    auto result = wrap("type", string(type));
    put(result.get(), "value", std::move(value));
    return result;
}

const mlvm_k_value *member(const mlvm_k_value *tree, std::string_view key)
{
    const auto *value = get(tree, key);
    assert(value);
    return value;
}

Value run(const char *operation, const mlvm_k_value *source, bool valid = true)
{
    auto options = wrap("operation", string(operation));
    auto payload = wrap("data", clone(source));
    auto envelope = owned(mlvm_ilkern_run("langsys.ffi.variadic_adapter", payload.get(), options.get()));
    const auto *result = member(envelope.get(), "result");
    assert(text(member(result, "status")) == (valid ? "ok" : "error"));
    return clone(member(result, "value"));
}

void compare_bytes(const mlvm_k_value *actual, const std::vector<unsigned char> &expected,
                   size_t offset, size_t count)
{
    assert(actual->kind == MLVM_K_ARRAY && actual->as.array.len == expected.size());
    for (size_t i = offset; i < offset + count; ++i)
        assert(actual->as.array.items[i]->as.integer == expected[i]);
}
#endif

int main()
{
#if !defined(__linux__) || !defined(__x86_64__)
    return 77;
#else
    NativeSnapshot native{};
    capture(&native, 9, 10, 11, 12, 13, 14, 15, 16,
            1.5, 2.5, 3.5, 4.5, 5.5, 6.5, 7.5, 8.5, 9.5);
    auto source = wrap("target_abi", string("amd64-sysv"));
    put(source.get(), "fixed_count", integer(2));
    auto args = array();
    push(args.get(), argument("ptr", clone(nullptr)));
    push(args.get(), argument("i32", integer(9)));
    for (int i = 10; i <= 16; ++i)
        push(args.get(), argument("i32", integer(i)));
    for (int i = 1; i <= 9; ++i)
        push(args.get(), argument("f64", owned(mlvm_k_number(i + .5))));
    put(source.get(), "arguments", std::move(args));
    const auto built = run("build_va_list", source.get());
    auto current = clone(member(built.get(), "va_list"));
    assert(member(current.get(), "gp_offset")->as.integer == native.list.gp_offset);
    assert(member(current.get(), "fp_offset")->as.integer == native.list.fp_offset);
    const auto *registers = member(current.get(), "register_save_area");
    for (size_t i = 2; i < 6; ++i)
        compare_bytes(registers, native.registers, i * 8, 4);
    for (size_t i = 0; i < 8; ++i)
        compare_bytes(registers, native.registers, 48 + i * 16, 8);
    const auto *overflow = member(current.get(), "overflow_arg_area");
    // Three integer stack arguments and one floating stack argument.
    assert(overflow->as.array.len == 32);
    for (size_t i = 0; i < native.overflow.size(); ++i)
        if (i % 8 < 4 || i >= 24)
            assert(overflow->as.array.items[i]->as.integer == native.overflow[i]);

    for (int i = 10; i <= 16; ++i) {
        auto request = wrap("target_abi", string("amd64-sysv"));
        put(request.get(), "va_list", clone(current.get()));
        put(request.get(), "type", string("i32"));
        const auto result = run("read_va_arg", request.get());
        assert(member(result.get(), "value")->as.integer == i);
        current = clone(member(result.get(), "va_list"));
    }
    for (int i = 1; i <= 9; ++i) {
        auto request = wrap("target_abi", string("amd64-sysv"));
        put(request.get(), "va_list", clone(current.get()));
        put(request.get(), "type", string("f64"));
        const auto result = run("read_va_arg", request.get());
        assert(member(result.get(), "value")->as.number == i + .5);
        current = clone(member(result.get(), "va_list"));
    }
    auto exhausted = wrap("target_abi", string("amd64-sysv"));
    put(exhausted.get(), "va_list", clone(current.get()));
    put(exhausted.get(), "type", string("i32"));
    run("read_va_arg", exhausted.get(), false);
    auto wrong = wrap("target_abi", string("amd64-sysv"));
    put(wrong.get(), "va_list", clone(member(built.get(), "va_list")));
    put(wrong.get(), "type", string("f64"));
    run("read_va_arg", wrong.get(), false);
    assert(member(member(built.get(), "va_list"), "cursor")->as.integer == 0);
#endif
}
