/* Standalone regression test; link with src/vm/jit.c and SLJIT. */
#include "chomsky3/jit.h"
#include "chomsky3/bytecode.h"

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Minimal allocator for testing the JIT independently of the rest of the library. */
void *chomsky3_malloc_internal(size_t size, const char *file, int line, const char *function) {
    (void)file; (void)line; (void)function;
    return malloc(size);
}
void chomsky3_free_internal(void *ptr, const char *file, int line, const char *function) {
    (void)file; (void)line; (void)function;
    free(ptr);
}
char *chomsky3_strdup_internal(const char *s, const char *file, int line, const char *function) {
    (void)file; (void)line; (void)function;
    size_t n = strlen(s) + 1;
    char *copy = malloc(n);
    if (copy) memcpy(copy, s, n);
    return copy;
}

int main(void) {
    chomsky3_jit_config_t config;
    chomsky3_bytecode_t bytecode = {0};
    chomsky3_jit_code_t *code = (chomsky3_jit_code_t *)(uintptr_t)1;
    /* The compiler stores but does not dereference the context. */
    int context;
    assert(chomsky3_jit_compile(NULL, &bytecode, &code) == CHOMSKY3_ERROR_INVALID_ARGUMENT);
    for (int cached = 0; cached < 2; ++cached) {
        chomsky3_jit_config_default(&config);
        if (!cached) config.cache_policy = CHOMSKY3_JIT_CACHE_NONE;
        chomsky3_jit_compiler_t *compiler =
            chomsky3_jit_compiler_create((chomsky3_context_t *)&context, &config);
        assert(compiler != NULL);
        for (int i = 0; i < 2; ++i) {
            code = (chomsky3_jit_code_t *)(uintptr_t)1;
            assert(chomsky3_jit_compile(compiler, &bytecode, &code) == CHOMSKY3_ERROR_COMPILATION_FAILED);
            assert(code == NULL);
        }
        chomsky3_jit_compiler_destroy(compiler);
    }
    return 0;
}
