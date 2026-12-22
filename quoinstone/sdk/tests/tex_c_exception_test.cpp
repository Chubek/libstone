#include <quoinstone/tex_c.h>
#include <cassert>
#include <cstdlib>
#include <new>
#include <stdexcept>

static int fail_allocation = 0;
void *operator new(std::size_t n) {
    if (fail_allocation == 1) { fail_allocation = 0; throw std::bad_alloc(); }
    if (fail_allocation == 2) { fail_allocation = 0; throw std::runtime_error("injected"); }
    if (void *p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }

int main() {
    quointex_v1_options *options = nullptr;
    fail_allocation = 1;
    assert(quointex_v1_options_create(&options) == QUOINTEX_V1_OUT_OF_MEMORY && !options);
    fail_allocation = 2;
    assert(quointex_v1_options_create(&options) == QUOINTEX_V1_INTERNAL_ERROR && !options);
    assert(quointex_v1_options_create(&options) == QUOINTEX_V1_OK);
    const char *long_string = "a sufficiently long string to force a heap allocation in std::string";
    fail_allocation = 1;
    assert(quointex_v1_options_set_filename(options, long_string) == QUOINTEX_V1_OUT_OF_MEMORY);
    fail_allocation = 2;
    assert(quointex_v1_options_set_language(options, long_string) == QUOINTEX_V1_INTERNAL_ERROR);
    quointex_v1_engine *engine = nullptr;
    assert(quointex_v1_engine_create(&engine) == QUOINTEX_V1_OK);
    quointex_v1_result *result = nullptr;
    fail_allocation = 1;
    assert(quointex_v1_compile_with_options(engine, "x", 1, options, &result) == QUOINTEX_V1_OUT_OF_MEMORY && !result);
    fail_allocation = 2;
    assert(quointex_v1_compile_with_options(engine, "x", 1, options, &result) == QUOINTEX_V1_INTERNAL_ERROR && !result);
    fail_allocation = 1;
    assert(quointex_v1_compile(engine, "x", 1, QUOINTEX_V1_TEXT, &result) == QUOINTEX_V1_OUT_OF_MEMORY && !result);
    quointex_v1_engine_destroy(engine);
    quointex_v1_options_destroy(options);
}
