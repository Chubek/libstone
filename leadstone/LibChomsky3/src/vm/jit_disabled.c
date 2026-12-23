/* Keep the JIT interfaces linkable in builds without the SLJIT backend. */

#include "chomsky3/jit.h"

void chomsky3_jit_config_default(chomsky3_jit_config_t *config)
{
    if (config) {
        *config = (chomsky3_jit_config_t){
            .target_arch = chomsky3_jit_detect_arch(),
            .flags = CHOMSKY3_JIT_FLAG_OPTIMIZE,
            .opt_level = CHOMSKY3_JIT_OPT_STANDARD,
            .stack_size = 64 * 1024,
            .use_scratch_registers = true,
            .inline_threshold = 50,
            .unroll_factor = 4,
            .eliminate_dead_code = true,
            .constant_folding = true,
            .common_subexpr_elim = true,
            .cache_policy = CHOMSKY3_JIT_CACHE_MEMORY,
            .cache_size = 16 * 1024 * 1024,
            .prefetch_enabled = true,
            .align_loops = true,
        };
    }
}

chomsky3_arch_t chomsky3_jit_detect_arch(void)
{
#if defined(__x86_64__) || defined(_M_X64)
    return CHOMSKY3_ARCH_X86_64;
#elif defined(__i386__) || defined(_M_IX86)
    return CHOMSKY3_ARCH_X86;
#elif defined(__aarch64__) || defined(_M_ARM64)
    return CHOMSKY3_ARCH_ARM64;
#elif defined(__arm__) || defined(_M_ARM)
#if defined(__thumb2__)
    return CHOMSKY3_ARCH_ARM_THUMB2;
#else
    return CHOMSKY3_ARCH_ARM;
#endif
#elif defined(__mips64)
    return CHOMSKY3_ARCH_MIPS64;
#elif defined(__mips__)
    return CHOMSKY3_ARCH_MIPS;
#elif defined(__powerpc64__) || defined(__ppc64__)
    return CHOMSKY3_ARCH_PPC64;
#elif defined(__powerpc__) || defined(__ppc__)
    return CHOMSKY3_ARCH_PPC;
#elif defined(__sparc__)
    return CHOMSKY3_ARCH_SPARC;
#elif defined(__s390x__)
    return CHOMSKY3_ARCH_S390X;
#elif defined(__riscv) && (__riscv_xlen == 64)
    return CHOMSKY3_ARCH_RISCV64;
#elif defined(__riscv)
    return CHOMSKY3_ARCH_RISCV;
#else
    return CHOMSKY3_ARCH_UNKNOWN;
#endif
}

bool chomsky3_jit_is_available(chomsky3_arch_t arch)
{
    (void)arch;
    return false;
}

const char *chomsky3_jit_arch_name(chomsky3_arch_t arch)
{
    switch (arch) {
        case CHOMSKY3_ARCH_X86: return "x86";
        case CHOMSKY3_ARCH_X86_64: return "x86-64";
        case CHOMSKY3_ARCH_ARM: return "ARM";
        case CHOMSKY3_ARCH_ARM64: return "ARM64";
        case CHOMSKY3_ARCH_ARM_THUMB2: return "ARM Thumb-2";
        case CHOMSKY3_ARCH_MIPS: return "MIPS";
        case CHOMSKY3_ARCH_MIPS64: return "MIPS64";
        case CHOMSKY3_ARCH_PPC: return "PowerPC";
        case CHOMSKY3_ARCH_PPC64: return "PowerPC64";
        case CHOMSKY3_ARCH_SPARC: return "SPARC";
        case CHOMSKY3_ARCH_S390X: return "S390x";
        case CHOMSKY3_ARCH_RISCV: return "RISC-V";
        case CHOMSKY3_ARCH_RISCV64: return "RISC-V64";
        default: return "Unknown";
    }
}

chomsky3_jit_compiler_t *chomsky3_jit_compiler_create(
    chomsky3_context_t *ctx,
    const chomsky3_jit_config_t *config
) {
    (void)ctx;
    (void)config;
    return NULL;
}

void chomsky3_jit_compiler_destroy(chomsky3_jit_compiler_t *compiler)
{
    (void)compiler;
}

chomsky3_error_t chomsky3_jit_compile(
    chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_code_t **code
) {
    (void)compiler;
    (void)bytecode;
    if (code) {
        *code = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_compile_ex(
    chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_flags_t flags,
    chomsky3_jit_opt_level_t opt_level,
    chomsky3_jit_code_t **code
) {
    (void)flags;
    (void)opt_level;
    return chomsky3_jit_compile(compiler, bytecode, code);
}

chomsky3_error_t chomsky3_jit_execute(
    const chomsky3_jit_code_t *code,
    const char *input,
    size_t length,
    size_t offset,
    chomsky3_match_t **match
) {
    (void)code;
    (void)input;
    (void)length;
    (void)offset;
    if (match) {
        *match = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_execute_captures(
    const chomsky3_jit_code_t *code,
    const char *input,
    size_t length,
    size_t offset,
    size_t *captures,
    size_t num_captures,
    chomsky3_match_t **match
) {
    (void)captures;
    (void)num_captures;
    return chomsky3_jit_execute(code, input, length, offset, match);
}

void chomsky3_jit_code_free(chomsky3_jit_code_t *code)
{
    (void)code;
}

void chomsky3_jit_code_ref(chomsky3_jit_code_t *code)
{
    (void)code;
}

void chomsky3_jit_code_unref(chomsky3_jit_code_t *code)
{
    (void)code;
}

chomsky3_error_t chomsky3_jit_cache_enable(
    chomsky3_jit_compiler_t *compiler,
    chomsky3_jit_cache_policy_t policy,
    size_t cache_size,
    const char *cache_dir
) {
    (void)compiler;
    (void)policy;
    (void)cache_size;
    (void)cache_dir;
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

void chomsky3_jit_cache_disable(chomsky3_jit_compiler_t *compiler)
{
    (void)compiler;
}

chomsky3_error_t chomsky3_jit_cache_clear(chomsky3_jit_compiler_t *compiler)
{
    (void)compiler;
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_cache_get(
    chomsky3_jit_compiler_t *compiler,
    const char *cache_key,
    chomsky3_jit_code_t **code
) {
    (void)compiler;
    (void)cache_key;
    if (code) {
        *code = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_cache_put(
    chomsky3_jit_compiler_t *compiler,
    const char *cache_key,
    const chomsky3_jit_code_t *code
) {
    (void)compiler;
    (void)cache_key;
    (void)code;
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_cache_key(
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_flags_t flags,
    chomsky3_jit_opt_level_t opt_level,
    char *key,
    size_t key_size
) {
    (void)bytecode;
    (void)flags;
    (void)opt_level;
    if (key && key_size > 0) {
        key[0] = '\0';
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

void chomsky3_jit_get_stats(
    const chomsky3_jit_compiler_t *compiler,
    chomsky3_jit_stats_t *stats
) {
    (void)compiler;
    if (stats) {
        *stats = (chomsky3_jit_stats_t){0};
    }
}

void chomsky3_jit_reset_stats(chomsky3_jit_compiler_t *compiler)
{
    (void)compiler;
}

chomsky3_error_t chomsky3_jit_benchmark(
    chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode,
    const char *input,
    size_t length,
    size_t iterations,
    chomsky3_jit_benchmark_t *result
) {
    (void)compiler;
    (void)bytecode;
    (void)input;
    (void)length;
    (void)iterations;
    if (result) {
        *result = (chomsky3_jit_benchmark_t){0};
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_disassemble(
    const chomsky3_jit_code_t *code,
    char **output
) {
    (void)code;
    if (output) {
        *output = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_dump(
    const chomsky3_jit_code_t *code,
    const char *filename,
    const char *format
) {
    (void)code;
    (void)filename;
    (void)format;
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_code_info(
    const chomsky3_jit_code_t *code,
    char **output
) {
    (void)code;
    if (output) {
        *output = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

bool chomsky3_jit_code_is_valid(const chomsky3_jit_code_t *code)
{
    (void)code;
    return false;
}

size_t chomsky3_jit_code_size(const chomsky3_jit_code_t *code)
{
    (void)code;
    return 0;
}

chomsky3_arch_t chomsky3_jit_code_arch(const chomsky3_jit_code_t *code)
{
    (void)code;
    return CHOMSKY3_ARCH_UNKNOWN;
}

float chomsky3_jit_estimate_speedup(
    const chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode
) {
    (void)compiler;
    (void)bytecode;
    return 0.0f;
}

bool chomsky3_jit_is_suitable(const chomsky3_bytecode_t *bytecode)
{
    (void)bytecode;
    return false;
}

const char *chomsky3_jit_version(void)
{
    return "unavailable";
}

const char *chomsky3_jit_backend_version(void)
{
    return "unavailable";
}

void chomsky3_jit_supported_archs(chomsky3_arch_t **archs, size_t *count)
{
    if (archs) {
        *archs = NULL;
    }
    if (count) {
        *count = 0;
    }
}

chomsky3_error_t chomsky3_jit_cpu_features(chomsky3_arch_t arch, char **features)
{
    (void)arch;
    if (features) {
        *features = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_code_clone(
    const chomsky3_jit_code_t *code,
    chomsky3_jit_code_t **cloned
) {
    (void)code;
    if (cloned) {
        *cloned = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_code_serialize(
    const chomsky3_jit_code_t *code,
    uint8_t **buffer,
    size_t *size
) {
    (void)code;
    if (buffer) {
        *buffer = NULL;
    }
    if (size) {
        *size = 0;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

chomsky3_error_t chomsky3_jit_code_deserialize(
    chomsky3_context_t *ctx,
    const uint8_t *buffer,
    size_t size,
    chomsky3_jit_code_t **code
) {
    (void)ctx;
    (void)buffer;
    (void)size;
    if (code) {
        *code = NULL;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

/* Compatibility entry points from jit_sljit.c. */
int chomsky3_jit_sljit_compile(
    const void *bytecode,
    size_t bytecode_size,
    chomsky3_jit_config_t *config,
    void **out_code,
    size_t *out_size
) {
    (void)bytecode;
    (void)bytecode_size;
    (void)config;
    if (out_code) {
        *out_code = NULL;
    }
    if (out_size) {
        *out_size = 0;
    }
    return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
}

void chomsky3_jit_sljit_free(void *code)
{
    (void)code;
}

const char *chomsky3_jit_sljit_version(void)
{
    return NULL;
}

int chomsky3_jit_sljit_is_supported(void)
{
    return 0;
}
