/* tests/sdk/ffi.cpp - standalone tests for the Tilly FFI module.
 *
 * Build and run:
 *   c++ -std=c++20 -I include -I src/sdk tests/sdk/ffi.cpp src/sdk/ffi.cpp \
 *       -o /tmp/ffi_test && /tmp/ffi_test
 *
 * The FFI only needs a diagnostics object for the failure diagnostics.  So the
 * test can run before (or without) src/sdk/diagnostics.cpp, every diagnostics
 * entry point used here is also provided as a weak fallback below.  When the
 * real value/diagnostics translation units are linked, their strong
 * definitions win and the test exercises the real collector instead.
 *
 * The helper shared object is compiled at test time with `cc`.  When no C
 * compiler is available the library-dependent checks are skipped with a
 * notice; the rest of the suite still runs.
 */
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <unistd.h>

#include "tilly/TillyCore.h"
#include "tilly/TillyDiagnostics.h"
#include "tilly/TillyFFI.h"

/* ------------------------------------------------------------------ */
/* Weak diagnostics fallback                                          */
/* ------------------------------------------------------------------ */

#if defined(__GNUC__)
#define TILLY_TEST_WEAK __attribute__((weak))
#else
#define TILLY_TEST_WEAK
#endif

namespace {

int fallback_token = 0;
size_t fallback_errors = 0;
char fallback_code[64] = {0};
char fallback_message[256] = {0};
tilly_diagnostic_t fallback_record{};

} // namespace

extern "C" {

TILLY_TEST_WEAK tilly_diagnostics_t *tilly_diagnostics_create(void) {
    return reinterpret_cast<tilly_diagnostics_t *>(&fallback_token);
}

TILLY_TEST_WEAK void tilly_diagnostics_destroy(tilly_diagnostics_t *) {}

TILLY_TEST_WEAK int tilly_diagnostics_error(tilly_diagnostics_t *, const char *code,
                                            tilly_span_t, const char *format, ...) {
    ++fallback_errors;
    std::snprintf(fallback_code, sizeof fallback_code, "%s", code ? code : "");
    va_list args;
    va_start(args, format);
    std::vsnprintf(fallback_message, sizeof fallback_message, format, args);
    va_end(args);

    fallback_record.struct_size = sizeof(tilly_diagnostic_t);
    fallback_record.severity = TILLY_SEVERITY_ERROR;
    fallback_record.code = fallback_code;
    fallback_record.message = fallback_message;
    fallback_record.source = nullptr;
    fallback_record.span = tilly_span_t{};
    return 1;
}

TILLY_TEST_WEAK size_t tilly_diagnostics_count(const tilly_diagnostics_t *,
                                               tilly_severity_t minimum) {
    if (minimum > TILLY_SEVERITY_ERROR)
        return 0;
    return fallback_errors;
}

TILLY_TEST_WEAK const tilly_diagnostic_t *
tilly_diagnostics_at(const tilly_diagnostics_t *, size_t index) {
    if (index != 0 || fallback_errors == 0)
        return nullptr;
    return &fallback_record;
}

TILLY_TEST_WEAK void tilly_diagnostics_clear(tilly_diagnostics_t *) {
    fallback_errors = 0;
    fallback_code[0] = '\0';
    fallback_message[0] = '\0';
}

} // extern "C"

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

namespace {

char g_library_path[256] = {0};
char g_source_path[256] = {0};

const char *kHelperSource = R"TILLY(
#include <stddef.h>

long long tilly_ffi_test_addl(long long a, long long b) { return a + b; }

int tilly_ffi_test_add(int a, int b) { return a + b; }

const char *tilly_ffi_test_echo(const char *text) {
    return text ? text : "(null)";
}

void *tilly_ffi_test_identity(void *pointer) { return pointer; }

void tilly_ffi_test_store(int *slot, int value) {
    if (slot) *slot = value;
}

long long tilly_ffi_test_sum8(long long a, long long b, long long c, long long d,
                              long long e, long long f, long long g, long long h) {
    return a + b + c + d + e + f + g + h;
}
)TILLY";

bool have_cc() {
    int status = std::system("cc --version >/dev/null 2>&1");
    return status == 0;
}

bool write_helper_source() {
    std::snprintf(g_source_path, sizeof g_source_path, "/tmp/tilly_ffi_test_%ld.c",
                  static_cast<long>(::getpid()));
    std::FILE *file = std::fopen(g_source_path, "wb");
    if (!file)
        return false;
    size_t size = std::strlen(kHelperSource);
    bool ok = std::fwrite(kHelperSource, 1, size, file) == size;
    std::fclose(file);
    return ok;
}

bool build_helper_library() {
    std::snprintf(g_library_path, sizeof g_library_path, "/tmp/tilly_ffi_test_%ld.so",
                  static_cast<long>(::getpid()));
    char command[1024];
    std::snprintf(command, sizeof command, "cc -shared -fPIC -O1 -o '%s' '%s'",
                  g_library_path, g_source_path);
    return std::system(command) == 0;
}

void remove_helper_files() {
    if (g_source_path[0])
        std::remove(g_source_path);
    if (g_library_path[0])
        std::remove(g_library_path);
}

tilly_ffi_arg_t make_int(int64_t value) {
    tilly_ffi_arg_t arg{};
    arg.type = TILLY_FFI_INT;
    arg.as.integer = value;
    return arg;
}

tilly_ffi_arg_t make_pointer(void *value) {
    tilly_ffi_arg_t arg{};
    arg.type = TILLY_FFI_POINTER;
    arg.as.pointer = value;
    return arg;
}

tilly_ffi_arg_t make_cstring(const char *value) {
    tilly_ffi_arg_t arg{};
    arg.type = TILLY_FFI_CSTRING;
    arg.as.cstring = value;
    return arg;
}

/* Assert that the most recent diagnostics record is an error with `code`. */
void expect_diagnostic_code(tilly_diagnostics_t *diagnostics, const char *code) {
    assert(diagnostics != nullptr);
    assert(tilly_diagnostics_count(diagnostics, TILLY_SEVERITY_ERROR) >= 1);
    const tilly_diagnostic_t *record = tilly_diagnostics_at(diagnostics, 0);
    assert(record != nullptr);
    assert(record->code != nullptr);
    assert(std::strcmp(record->code, code) == 0);
    assert(record->severity == TILLY_SEVERITY_ERROR);
    assert(record->message != nullptr);
    assert(record->message[0] != '\0');
}

void test_open_failure_diagnostic(tilly_diagnostics_t *diagnostics) {
    tilly_diagnostics_clear(diagnostics);

    tilly_ffi_library_t *missing =
        tilly_ffi_open("/nonexistent/tilly/ffi/libmissing.so", TILLY_FFI_LAZY, diagnostics);
    assert(missing == nullptr);
    expect_diagnostic_code(diagnostics, "tilly.ffi.open");

    /* Flags do not change the failure path. */
    missing = tilly_ffi_open("/nonexistent/tilly/ffi/libmissing.so",
                             TILLY_FFI_NOW | TILLY_FFI_GLOBAL, diagnostics);
    assert(missing == nullptr);
    expect_diagnostic_code(diagnostics, "tilly.ffi.open");
}

void test_null_handles(tilly_diagnostics_t *diagnostics) {
    assert(tilly_ffi_symbol(nullptr, "getpid") == nullptr);
    assert(tilly_ffi_path(nullptr) == nullptr);
    tilly_ffi_close(nullptr);
    assert(tilly_ffi_host_symbol(nullptr) == nullptr);
    (void)diagnostics;
}

void test_host_symbols() {
    assert(tilly_ffi_host_symbol("nsuch_tilly_symbol_3c9f0b") == nullptr);

    void *getpid_symbol = tilly_ffi_host_symbol("getpid");
    assert(getpid_symbol != nullptr);

    tilly_ffi_arg_t result{};
    result.type = TILLY_FFI_INT;
    assert(tilly_ffi_call(getpid_symbol, nullptr, 0, &result) == TILLY_OK);
    assert(result.type == TILLY_FFI_INT);
    assert(result.as.integer == static_cast<int64_t>(::getpid()));

    /* A NULL result pointer means "ignore the return value". */
    assert(tilly_ffi_call(getpid_symbol, nullptr, 0, nullptr) == TILLY_OK);
}

void test_call_validation() {
    tilly_ffi_arg_t result{};
    result.type = TILLY_FFI_INT;

    assert(tilly_ffi_call(nullptr, nullptr, 0, &result) == TILLY_INVALID_ARGUMENT);

    tilly_ffi_arg_t args[9];
    for (tilly_ffi_arg_t &arg : args)
        arg = make_int(1);
    assert(tilly_ffi_call(reinterpret_cast<void *>(1), args, 9, &result) ==
           TILLY_INVALID_ARGUMENT);

    assert(tilly_ffi_call(reinterpret_cast<void *>(1), nullptr, 2, &result) ==
           TILLY_INVALID_ARGUMENT);

    /* An invalid argument tag is rejected before any call happens. */
    tilly_ffi_arg_t bad_arg = make_int(1);
    bad_arg.type = static_cast<tilly_ffi_type_t>(99);
    assert(tilly_ffi_call(reinterpret_cast<void *>(1), &bad_arg, 1, &result) ==
           TILLY_INVALID_ARGUMENT);

    result.type = static_cast<tilly_ffi_type_t>(99);
    void *getpid_symbol = tilly_ffi_host_symbol("getpid");
    assert(getpid_symbol != nullptr);
    assert(tilly_ffi_call(getpid_symbol, nullptr, 0, &result) == TILLY_INVALID_ARGUMENT);
}

void test_library(tilly_diagnostics_t *diagnostics) {
    tilly_diagnostics_clear(diagnostics);

    tilly_ffi_library_t *library =
        tilly_ffi_open(g_library_path, TILLY_FFI_NOW, diagnostics);
    assert(library != nullptr);
    assert(tilly_ffi_path(library) != nullptr);
    assert(std::strcmp(tilly_ffi_path(library), g_library_path) == 0);

    /* Reopening with GLOBAL visibility must also work. */
    tilly_ffi_library_t *global =
        tilly_ffi_open(g_library_path, TILLY_FFI_LAZY | TILLY_FFI_GLOBAL, diagnostics);
    assert(global != nullptr);
    assert(std::strcmp(tilly_ffi_path(global), g_library_path) == 0);
    tilly_ffi_close(global);

    void *add = tilly_ffi_symbol(library, "tilly_ffi_test_add");
    assert(add != nullptr);
    void *echo = tilly_ffi_symbol(library, "tilly_ffi_test_echo");
    assert(echo != nullptr);
    void *identity = tilly_ffi_symbol(library, "tilly_ffi_test_identity");
    assert(identity != nullptr);
    void *store = tilly_ffi_symbol(library, "tilly_ffi_test_store");
    assert(store != nullptr);
    void *sum8 = tilly_ffi_symbol(library, "tilly_ffi_test_sum8");
    assert(sum8 != nullptr);

    /* Missing and NULL symbol names are reported, not fatal. */
    tilly_diagnostics_clear(diagnostics);
    assert(tilly_ffi_symbol(library, "tilly_ffi_test_absent") == nullptr);
    expect_diagnostic_code(diagnostics, "tilly.ffi.symbol");

    tilly_diagnostics_clear(diagnostics);
    assert(tilly_ffi_symbol(library, nullptr) == nullptr);
    expect_diagnostic_code(diagnostics, "tilly.ffi.symbol");

    /* int add(int, int) */
    {
        tilly_ffi_arg_t args[2] = {make_int(2), make_int(3)};
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_INT;
        assert(tilly_ffi_call(add, args, 2, &result) == TILLY_OK);
        assert(result.type == TILLY_FFI_INT);
        assert(result.as.integer == 5);

        args[0] = make_int(1 << 20);
        args[1] = make_int(5);
        assert(tilly_ffi_call(add, args, 2, &result) == TILLY_OK);
        assert(result.as.integer == (1 << 20) + 5);
    }

    /* long long addl(long long, long long): TILLY_FFI_INT round-trips the
     * full 64-bit return register, including negative values. */
    {
        void *addl = tilly_ffi_symbol(library, "tilly_ffi_test_addl");
        assert(addl != nullptr);
        tilly_ffi_arg_t args[2] = {make_int(-7), make_int(4)};
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_INT;
        assert(tilly_ffi_call(addl, args, 2, &result) == TILLY_OK);
        assert(result.type == TILLY_FFI_INT);
        assert(result.as.integer == -3);
    }

    /* const char *echo(const char *), including a NULL CSTRING argument. */
    {
        tilly_ffi_arg_t args[1] = {make_cstring("hello ffi")};
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_CSTRING;
        assert(tilly_ffi_call(echo, args, 1, &result) == TILLY_OK);
        assert(result.type == TILLY_FFI_CSTRING);
        assert(result.as.cstring != nullptr);
        assert(std::strcmp(result.as.cstring, "hello ffi") == 0);

        args[0] = make_cstring(nullptr);
        assert(tilly_ffi_call(echo, args, 1, &result) == TILLY_OK);
        assert(result.as.cstring != nullptr);
        assert(std::strcmp(result.as.cstring, "(null)") == 0);
    }

    /* void *identity(void *) */
    {
        int sentinel = 0;
        tilly_ffi_arg_t args[1] = {make_pointer(&sentinel)};
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_POINTER;
        assert(tilly_ffi_call(identity, args, 1, &result) == TILLY_OK);
        assert(result.type == TILLY_FFI_POINTER);
        assert(result.as.pointer == &sentinel);
    }

    /* void store(int *, int) - pointer plus integer, void result. */
    {
        int slot = 0;
        tilly_ffi_arg_t args[2] = {make_pointer(&slot), make_int(42)};
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_VOID;
        assert(tilly_ffi_call(store, args, 2, &result) == TILLY_OK);
        assert(result.type == TILLY_FFI_VOID);
        assert(slot == 42);
    }

    /* long long sum8(long long x 8) - the full register/stack argument path. */
    {
        tilly_ffi_arg_t args[8];
        for (int index = 0; index < 8; ++index)
            args[index] = make_int(index + 1);
        tilly_ffi_arg_t result{};
        result.type = TILLY_FFI_INT;
        assert(tilly_ffi_call(sum8, args, 8, &result) == TILLY_OK);
        assert(result.as.integer == 36);

        args[0] = make_int(-100);
        args[7] = make_int(0);
        assert(tilly_ffi_call(sum8, args, 8, &result) == TILLY_OK);
        assert(result.as.integer == -100 + 2 + 3 + 4 + 5 + 6 + 7 + 0);
    }

    tilly_ffi_close(library);
}

} // namespace

int main() {
    tilly_diagnostics_t *diagnostics = tilly_diagnostics_create();
    assert(diagnostics != nullptr);

    test_open_failure_diagnostic(diagnostics);
    test_null_handles(diagnostics);
    test_host_symbols();
    test_call_validation();

    if (!have_cc()) {
        std::printf("ffi: cc is unavailable; skipping shared-library tests\n");
        tilly_diagnostics_destroy(diagnostics);
        std::printf("ffi tests passed\n");
        return 0;
    }

    if (!write_helper_source() || !build_helper_library()) {
        std::printf("ffi: could not build the helper shared object; "
                    "skipping shared-library tests\n");
        std::remove(g_source_path);
        tilly_diagnostics_destroy(diagnostics);
        std::printf("ffi tests passed\n");
        return 0;
    }

    test_library(diagnostics);
    remove_helper_files();

    tilly_diagnostics_destroy(diagnostics);
    std::printf("ffi tests passed\n");
    return 0;
}
