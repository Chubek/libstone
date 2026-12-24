#include "sequentir/extension.h"
#include "sequentir/interop.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

#define CHECK(condition) do { \
    if(!(condition)) { \
        std::cerr << __FILE__ << ':' << __LINE__ << ": " #condition "\n"; \
        std::abort(); \
    } \
} while(false)

using Context = std::unique_ptr<seq_context, decltype(&seq_destroy)>;

static int collect(void* user, const char* data, std::size_t length) {
    static_cast<std::string*>(user)->assign(data, length);
    return 0;
}

static int echo(seq_context*, const char* input, seq_sink output, void* user) {
    return output(user, input, std::strlen(input));
}

static int stateful_echo(void*, const seq_extension_host_v1*, seq_context* ctx,
                         const char* input, seq_sink output, void* user) {
    return echo(ctx, input, output, user);
}

static int initialized = 0;
static std::string finalized;
static int fail_initialize(void** state) {
    ++initialized;
    *state = &initialized;
    return 9;
}

static void finalize_failed(void* state) {
    CHECK(state == &initialized);
    finalized += 'F';
}

static int initialize_first(void** state) {
    ++initialized;
    *state = &initialized;
    return 0;
}

static void finalize_first(void* state) {
    CHECK(state == &initialized);
    finalized += '1';
}

static void finalize_second(void* state) {
    CHECK(!state);
    finalized += '2';
}

static void static_extensions() {
    Context c(seq_create(), seq_destroy);
    CHECK(c && seq_version() == 1);
    const seq_extension_export_v1 exports[] = {{"fixture.echo", stateful_echo}};
    seq_extension_v1 descriptor{
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "first",
        1, exports, fail_initialize, finalize_failed
    };
    std::string output;
    CHECK(seq_register_extension(c.get(), nullptr));
    auto invalid = descriptor;
    ++invalid.abi_version;
    CHECK(seq_register_extension(c.get(), &invalid));
    CHECK(std::string(seq_error(c.get())).find("incompatible") != std::string::npos);
    invalid = descriptor;
    invalid.struct_size = 0;
    CHECK(seq_register_extension(c.get(), &invalid));
    const seq_extension_export_v1 clashes[] = {
        {"fixture.echo", stateful_echo}, {"std.version.get", stateful_echo}
    };
    invalid = descriptor;
    invalid.exports = clashes;
    invalid.export_count = 2;
    CHECK(seq_register_extension(c.get(), &invalid));
    const seq_extension_export_v1 duplicated[] = {
        {"fixture.echo", stateful_echo}, {"fixture.echo", stateful_echo}
    };
    invalid.exports = duplicated;
    CHECK(seq_register_extension(c.get(), &invalid));
    const seq_extension_export_v1 null_fn[] = {{"fixture.echo", nullptr}};
    invalid.export_count = 1;
    invalid.exports = null_fn;
    CHECK(seq_register_extension(c.get(), &invalid));
    CHECK(initialized == 0 && finalized.empty());
    CHECK(seq_invoke(c.get(), "fixture.echo", "", collect, &output));

    CHECK(seq_register_extension(c.get(), &descriptor));
    CHECK(std::string(seq_error(c.get())).find("status 9") != std::string::npos);
    CHECK(initialized == 1 && finalized == "F");
    CHECK(seq_invoke(c.get(), "fixture.echo", "", collect, &output));
    CHECK(seq_unload_extension(c.get(), "first"));
    descriptor.initialize = initialize_first;
    descriptor.finalize = finalize_first;
    struct ExtendedDescriptor {
        seq_extension_v1 known;
        unsigned extra;
    };
    ExtendedDescriptor more{descriptor, 42};
    more.known.struct_size = sizeof(more);
    CHECK(!seq_register_extension(c.get(), &more.known));
    CHECK(seq_register_extension(c.get(), &descriptor));
    CHECK(initialized == 2);
    CHECK(seq_register(c.get(), "fixture.echo", echo));
    CHECK(!seq_invoke(c.get(), "fixture.echo", "success", collect, &output) && output == "success");
    const seq_extension_v1 second{
        SEQ_EXTENSION_ABI_VERSION, sizeof(seq_extension_v1), "second",
        0, nullptr, nullptr, finalize_second
    };
    CHECK(!seq_register_extension(c.get(), &second));
    c.reset();
    CHECK(finalized == "F21");
}

static int during_callback(void* user, const char*, std::size_t) {
    auto c = static_cast<seq_context*>(user);
    CHECK(seq_unload_extension(c, "fixture"));
    CHECK(std::string(seq_error(c)).find("during a callback") != std::string::npos);
    seq_destroy(c);
    CHECK(std::string(seq_error(c)).find("during a callback") != std::string::npos);
    return 7;
}

static int legacy_twice(void*, const std::uint32_t* args, std::size_t count, std::uint32_t* result) {
    if(count != 1)return 1;
    *result = args[0] * 2;
    return 0;
}

static void native_interop(const char* fixture, const char* no_query) {
    Context c(seq_create(), seq_destroy);
    Context other(seq_create(), seq_destroy);
    CHECK(c && other);
    const seq_ffi_type mix[] = {SEQ_FFI_U32, SEQ_FFI_BOOL, SEQ_FFI_U32};
    const seq_ffi_type word[] = {SEQ_FFI_U32};
    const seq_ffi_type invalid_type[] = {UINT32_MAX};
    std::string output;
    auto invoke = [&](const char* name, const char* input) {
        return seq_invoke(c.get(), name, input, collect, &output);
    };
    auto run = [&](const char* input) { return invoke("std.eval.run", input); };
    const auto live = "start\nsequent 1\nextern live u32 seq_fixture_live x live\n"
                      "func start u32\njoin entry\ncut call.live -> x:u32\nreturn x\nend\n";
    CHECK(seq_load_extension(c.get(), ""));
    CHECK(seq_load_extension(c.get(), "/__sequentir_fixture_directory_does_not_exist__/fixture"));
    CHECK(std::string(seq_error(c.get())).find("cannot load shared library") != std::string::npos);
    CHECK(seq_load_extension(c.get(), no_query));
    CHECK(std::string(seq_error(c.get())).find(SEQ_EXTENSION_ENTRY_V1) != std::string::npos);
    CHECK(seq_bind_native_foreign(c.get(), "live", fixture, "missing", SEQ_FFI_U32, nullptr, 0));
    CHECK(std::string(seq_error(c.get())).find("missing shared library symbol") != std::string::npos);
    CHECK(seq_bind_native_foreign(c.get(), "live", fixture, "seq_fixture_live", SEQ_FFI_U32,
                                  invalid_type, 1));
    CHECK(!seq_bind_native_foreign(c.get(), "live", fixture, "seq_fixture_live", SEQ_FFI_U32, nullptr, 0));
    CHECK(seq_bind_foreign(c.get(), "live", legacy_twice, nullptr));
    CHECK(!seq_bind_foreign(c.get(), "legacy", legacy_twice, nullptr));
    CHECK(seq_bind_native_foreign(c.get(), "legacy", fixture, "seq_fixture_live", SEQ_FFI_U32, nullptr, 0));
    CHECK(!run(live) && output == "0");

    CHECK(!seq_load_extension(c.get(), fixture));
    CHECK(seq_load_extension(c.get(), fixture));
    CHECK(!run(live) && output == "1");
    CHECK(!invoke("fixture.version", "") && output == "1");
    CHECK(!invoke("fixture.count", "") && output == "1");
    CHECK(!invoke("fixture.count", "") && output == "2");
    CHECK(!invoke("std.library.list", "") && output.find("fixture.count\n") != std::string::npos);
    CHECK(seq_invoke(c.get(), "fixture.count", "", during_callback, c.get()) == 7);
    CHECK(!invoke("fixture.count", "") && output == "4");
    CHECK(seq_invoke(other.get(), "fixture.count", "", collect, &output));
    CHECK(!seq_register(other.get(), "fixture.version", echo));
    CHECK(seq_load_extension(other.get(), fixture));
    CHECK(seq_invoke(other.get(), "fixture.count", "", collect, &output));
    CHECK(!run(live) && output == "1");
    Context independent(seq_create(), seq_destroy);
    CHECK(independent && !seq_load_extension(independent.get(), fixture));
    CHECK(!seq_invoke(independent.get(), "fixture.count", "", collect, &output) && output == "1");
    CHECK(!run(live) && output == "2");
    independent.reset();
    CHECK(!run(live) && output == "1");

    CHECK(!seq_unload_extension(c.get(), "fixture"));
    CHECK(seq_unload_extension(c.get(), "fixture"));
    CHECK(invoke("fixture.count", ""));
    CHECK(!invoke("std.library.list", "") && output.find("fixture.count\n") == std::string::npos);
    CHECK(!run(live) && output == "0");
    CHECK(!seq_load_extension(c.get(), fixture));
    CHECK(!invoke("fixture.count", "") && output == "1");

    CHECK(!seq_bind_native_foreign(c.get(), "mix", fixture, "seq_fixture_mix", SEQ_FFI_U32, mix, 3));
    CHECK(!seq_bind_native_foreign(c.get(), "nonzero", fixture, "seq_fixture_nonzero", SEQ_FFI_BOOL, word, 1));
    CHECK(!seq_bind_native_foreign(c.get(), "bad", fixture, "seq_fixture_invalid_bool", SEQ_FFI_BOOL, nullptr, 0));
    const auto mix_result = "start 4294967295 1 4\nsequent 1\n"
        "extern mix u32 seq_fixture_mix x mix u32 bool u32\n"
        "func start u32\njoin entry a:u32 b:bool c:u32\ncut call.mix a b c -> x:u32\nreturn x\nend\n";
    CHECK(!run(mix_result) && output == "4294967291");
    std::string changed = mix_result;
    changed.replace(changed.find(" 1 "), 3, " 0 ");
    CHECK(!run(changed.c_str()) && output == "3");
    changed = mix_result;
    changed.replace(changed.find("seq_fixture_mix"), std::strlen("seq_fixture_mix"), "other_symbol");
    CHECK(run(changed.c_str()));
    CHECK(std::string(seq_error(c.get())).find("mismatch") != std::string::npos);
    CHECK(run("start 1 2 3\nsequent 1\nextern mix u32 seq_fixture_mix x mix u32 u32 u32\n"
              "func start u32\njoin entry a:u32 b:u32 c:u32\ncut call.mix a b c -> x:u32\nreturn x\nend\n"));
    CHECK(std::string(seq_error(c.get())).find("argument type mismatch") != std::string::npos);
    CHECK(run("start 1\nsequent 1\nextern mix u32 seq_fixture_mix x mix u32\n"
              "func start u32\njoin entry a:u32\ncut call.mix a -> x:u32\nreturn x\nend\n"));
    CHECK(std::string(seq_error(c.get())).find("mismatch") != std::string::npos);
    CHECK(!run("start 4294967295\nsequent 1\nextern nonzero bool seq_fixture_nonzero x nonzero u32\n"
               "func start bool\njoin entry a:u32\ncut call.nonzero a -> x:bool\nreturn x\nend\n") && output == "1");
    CHECK(run("start\nsequent 1\nextern bad bool seq_fixture_invalid_bool x bad\n"
              "func start bool\njoin entry\ncut call.bad -> x:bool\nreturn x\nend\n"));
    CHECK(std::string(seq_error(c.get())).find("invalid bool") != std::string::npos);
    CHECK(!run("start 4\nsequent 1\nextern legacy u32 unimportant x legacy u32\n"
               "func start u32\njoin entry a:u32\ncut call.legacy a -> x:u32\nreturn x\nend\n") && output == "8");
}

static void memory() {
    Context c(seq_create(), seq_destroy);
    CHECK(c);
    std::string output;
    auto invoke = [&](const char* name, const char* input) {
        return seq_invoke(c.get(), name, input, collect, &output);
    };
    CHECK(!invoke("std.memory.allocate", "5") && output == "1");
    CHECK(!invoke("std.memory.allocate", "5") && output == "2");
    CHECK(!seq_memory_write(c.get(), 1, 0, "a\0cde", 5));
    CHECK(!seq_memory_copy(c.get(), 1, 1, 1, 0, 4));
    CHECK(!seq_memory_read(c.get(), 1, 0, 5, collect, &output) && output == std::string("aa\0cd", 5));
    CHECK(!invoke("std.memory.copy", "2 0 1 0 5") && output == "copied");
    CHECK(invoke("std.memory.copy", "2 0 1 0 6"));
    CHECK(seq_memory_copy(c.get(), 2, 1, 1, 0, 5));
    CHECK(seq_memory_copy(c.get(), 2, SIZE_MAX, 1, 0, 0));
    CHECK(seq_memory_copy(c.get(), 2, 0, 3, 0, 0));
    CHECK(!seq_memory_copy(c.get(), 2, 5, 1, 5, 0));
    CHECK(!seq_memory_read(c.get(), 2, 0, 5, collect, &output) && output == std::string("aa\0cd", 5));
    CHECK(!invoke("std.memory.align_up", "17 16") && output == "32");
    CHECK(invoke("std.memory.align_up", "17 3"));
    CHECK(invoke("std.memory.align_up", (std::to_string(SIZE_MAX) + " 2").c_str()));
}

int main(int argc, char** argv) {
    CHECK(argc == 3);
    static_extensions();
    native_interop(argv[1], argv[2]);
    memory();
}
