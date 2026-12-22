/**
 * libchomsky3 - JIT Compilation Implementation
 * 
 * Just-In-Time compiler for compiling bytecode to native machine code
 * using the SLJIT (Stack-Less Just-In-Time) compiler backend.
 */

#include "chomsky3/jit.h"
#include "chomsky3/bytecode.h"
#include "chomsky3/util/error.h"
#include "chomsky3/util/memory.h"

#include <inttypes.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

/* SLJIT backend */
#include <sljitLir.h>

/* Platform detection */
#if defined(__x86_64__) || defined(_M_X64)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_X86_64
#elif defined(__i386__) || defined(_M_IX86)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_X86
#elif defined(__aarch64__) || defined(_M_ARM64)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_ARM64
#elif defined(__arm__) || defined(_M_ARM)
    #ifdef __thumb2__
        #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_ARM_THUMB2
    #else
        #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_ARM
    #endif
#elif defined(__mips64)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_MIPS64
#elif defined(__mips__)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_MIPS
#elif defined(__powerpc64__) || defined(__ppc64__)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_PPC64
#elif defined(__powerpc__) || defined(__ppc__)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_PPC
#elif defined(__sparc__)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_SPARC
#elif defined(__s390x__)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_S390X
#elif defined(__riscv) && (__riscv_xlen == 64)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_RISCV64
#elif defined(__riscv)
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_RISCV
#else
    #define CHOMSKY3_NATIVE_ARCH CHOMSKY3_ARCH_UNKNOWN
#endif

/* Constants */
#define CHOMSKY3_JIT_DEFAULT_STACK_SIZE (64 * 1024)
#define CHOMSKY3_JIT_DEFAULT_CACHE_SIZE (16 * 1024 * 1024)
#define CHOMSKY3_JIT_INLINE_THRESHOLD 50
#define CHOMSKY3_JIT_UNROLL_FACTOR 4

/* Cache entry */
typedef struct chomsky3_jit_cache_entry {
    char *key;
    chomsky3_jit_code_t *code;
    uint64_t timestamp;
    size_t access_count;
    struct chomsky3_jit_cache_entry *next;
    struct chomsky3_jit_cache_entry *prev;
} chomsky3_jit_cache_entry_t;

/* Code cache */
typedef struct {
    chomsky3_jit_cache_entry_t *head;
    chomsky3_jit_cache_entry_t *tail;
    size_t count;
    size_t total_size;
    size_t max_size;
    chomsky3_jit_cache_policy_t policy;
    char *cache_dir;
} chomsky3_jit_cache_t;

/* JIT compiler */
struct chomsky3_jit_compiler {
    chomsky3_jit_config_t config;
    
    /* Code cache */
    chomsky3_jit_cache_t *cache;
    
    /* Statistics */
    chomsky3_jit_stats_t stats;
};

typedef struct {
    chomsky3_jit_code_t public_code;
    chomsky3_bytecode_t bytecode;
    chomsky3_jit_opt_level_t opt_level;
} jit_code_t;

typedef struct {
    size_t slot;
    size_t start;
    size_t end;
} jit_capture_undo_t;

typedef struct {
    size_t end;
    size_t *captures;
    jit_capture_undo_t *undo;
    size_t undo_size;
    size_t undo_capacity;
} jit_result_t;

typedef int (SLJIT_FUNC *jit_native_func_t)(const char *, size_t, size_t, jit_result_t *);

static int jit_entry(const char *, size_t, size_t, size_t *, size_t *,
                     size_t *, size_t, void *);
static bool jit_same_bytecode(const chomsky3_bytecode_t *, const chomsky3_bytecode_t *);
static chomsky3_error_t jit_compile_bytecode(
    chomsky3_jit_compiler_t *compiler,
    jit_code_t *code
);

static uint64_t get_time_ns(void);

/* ========================================================================
 * Configuration and Initialization
 * ======================================================================== */

void chomsky3_jit_config_default(chomsky3_jit_config_t *config) {
    if (!config) return;
    
    memset(config, 0, sizeof(*config));
    
    config->target_arch = chomsky3_jit_detect_arch();
    config->flags = CHOMSKY3_JIT_FLAG_OPTIMIZE;
    config->opt_level = CHOMSKY3_JIT_OPT_STANDARD;
    
    config->max_code_size = 0; /* unlimited */
    config->stack_size = CHOMSKY3_JIT_DEFAULT_STACK_SIZE;
    config->use_scratch_registers = true;
    config->preserve_flags = false;
    
    config->inline_threshold = CHOMSKY3_JIT_INLINE_THRESHOLD;
    config->unroll_factor = CHOMSKY3_JIT_UNROLL_FACTOR;
    config->eliminate_dead_code = true;
    config->constant_folding = true;
    config->common_subexpr_elim = true;
    
    config->cache_policy = CHOMSKY3_JIT_CACHE_MEMORY;
    config->cache_size = CHOMSKY3_JIT_DEFAULT_CACHE_SIZE;
    config->cache_dir = NULL;
    
    config->prefetch_enabled = true;
    config->branch_prediction_hint = 0;
    config->align_loops = true;
    
    config->emit_comments = false;
    config->emit_line_info = false;
    config->dump_asm_file = NULL;
    
    config->compile_callback = NULL;
    config->error_callback = NULL;
    config->user_data = NULL;
}

chomsky3_arch_t chomsky3_jit_detect_arch(void) {
    return CHOMSKY3_NATIVE_ARCH;
}

bool chomsky3_jit_is_available(chomsky3_arch_t arch) {
#if defined(SLJIT_CONFIG_UNSUPPORTED) && SLJIT_CONFIG_UNSUPPORTED
    (void)arch;
    return false;
#else
    return arch != CHOMSKY3_ARCH_UNKNOWN && arch == CHOMSKY3_NATIVE_ARCH &&
           sizeof(size_t) == sizeof(sljit_sw);
#endif
}

const char *chomsky3_jit_arch_name(chomsky3_arch_t arch) {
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

/* ========================================================================
 * Compiler Creation and Destruction
 * ======================================================================== */

chomsky3_jit_compiler_t *chomsky3_jit_compiler_create(
    chomsky3_context_t *ctx,
    const chomsky3_jit_config_t *config
) {
    if (!ctx) return NULL;
    
    chomsky3_jit_compiler_t *compiler = chomsky3_malloc(sizeof(*compiler));
    if (!compiler) return NULL;
    
    memset(compiler, 0, sizeof(*compiler));
    /* Copy or use default config */
    if (config) {
        compiler->config = *config;
    } else {
        chomsky3_jit_config_default(&compiler->config);
    }
    
    /* Initialize cache if enabled */
    if (compiler->config.cache_policy != CHOMSKY3_JIT_CACHE_NONE) {
        compiler->cache = chomsky3_malloc(sizeof(*compiler->cache));
        if (compiler->cache) {
            memset(compiler->cache, 0, sizeof(*compiler->cache));
            compiler->cache->policy = compiler->config.cache_policy;
            compiler->cache->max_size = compiler->config.cache_size;
            if (compiler->config.cache_dir) {
                compiler->cache->cache_dir = chomsky3_strdup(compiler->config.cache_dir);
            }
        }
    }
    
    return compiler;
}

void chomsky3_jit_compiler_destroy(chomsky3_jit_compiler_t *compiler) {
    if (!compiler) return;
    
    /* Free cache */
    if (compiler->cache) {
        chomsky3_jit_cache_clear(compiler);
        if (compiler->cache->cache_dir) {
            chomsky3_free(compiler->cache->cache_dir);
        }
        chomsky3_free(compiler->cache);
    }
    
    chomsky3_free(compiler);
}

/* ========================================================================
 * Compilation
 * ======================================================================== */

chomsky3_error_t chomsky3_jit_compile(
    chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_code_t **code
) {
    if (!compiler) return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    return chomsky3_jit_compile_ex(
        compiler,
        bytecode,
        compiler->config.flags,
        compiler->config.opt_level,
        code
    );
}

chomsky3_error_t chomsky3_jit_compile_ex(
    chomsky3_jit_compiler_t *compiler,
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_flags_t flags,
    chomsky3_jit_opt_level_t opt_level,
    chomsky3_jit_code_t **code
) {
    if (!compiler || !bytecode || !code) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    *code = NULL;

    if (bytecode->header.magic != 0x43484F4D || !bytecode->instructions ||
        !bytecode->header.num_instructions ||
        (bytecode->header.data_size && !bytecode->data)) {
        return CHOMSKY3_ERROR_COMPILATION_FAILED;
    }
    if (!chomsky3_jit_is_available(compiler->config.target_arch)) {
        return CHOMSKY3_ERROR_JIT_NOT_AVAILABLE;
    }

    uint64_t start_time = get_time_ns();

    char cache_key[65];
    if (compiler->cache) {
        chomsky3_jit_cache_key(bytecode, flags, opt_level, cache_key, sizeof(cache_key));

        chomsky3_jit_code_t *cached = NULL;
        if (chomsky3_jit_cache_get(compiler, cache_key, &cached) == CHOMSKY3_OK && cached) {
            if (cached->func == jit_entry && cached->flags == (uint32_t)flags &&
                ((jit_code_t *)cached)->opt_level == opt_level &&
                jit_same_bytecode(bytecode, &((jit_code_t *)cached)->bytecode)) {
                *code = cached;
                compiler->stats.cache_hits++;
                return CHOMSKY3_OK;
            }
            chomsky3_jit_code_unref(cached);
        }
        compiler->stats.cache_misses++;
    }

    jit_code_t *native = calloc(1, sizeof(*native));
    if (!native) return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    chomsky3_jit_code_t *new_code = &native->public_code;
    new_code->arch = compiler->config.target_arch;
    new_code->flags = flags;
    new_code->ref_count = 1;
    new_code->bytecode_size = bytecode->total_size;
    native->opt_level = opt_level;

    /* Native code references its constants after the caller frees bytecode.
     * The instruction snapshot also verifies cache hits against hash collisions. */
    native->bytecode.header = bytecode->header;
    size_t count = bytecode->header.num_instructions;
    native->bytecode.instructions = calloc(count, sizeof(*bytecode->instructions));
    if (!native->bytecode.instructions) {
        chomsky3_jit_code_free(new_code);
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    memcpy(native->bytecode.instructions, bytecode->instructions,
           count * sizeof(*bytecode->instructions));
    if (bytecode->header.data_size) {
        native->bytecode.data = malloc(bytecode->header.data_size);
        if (!native->bytecode.data) {
            chomsky3_jit_code_free(new_code);
            return CHOMSKY3_ERROR_OUT_OF_MEMORY;
        }
        memcpy(native->bytecode.data, bytecode->data, bytecode->header.data_size);
    }

    chomsky3_error_t err = jit_compile_bytecode(compiler, native);
    if (err != CHOMSKY3_OK) {
        chomsky3_jit_code_free(new_code);
        return err;
    }
    
    /* Record compilation time */
    uint64_t end_time = get_time_ns();
    new_code->compile_time_ns = end_time - start_time;
    
    /* Update statistics */
    compiler->stats.total_compilations++;
    compiler->stats.total_compile_time_ns += new_code->compile_time_ns;
    compiler->stats.total_code_size += new_code->code_size;
    
    /* Store in cache */
    if (compiler->cache) {
        new_code->cache_key = chomsky3_strdup(cache_key);
        new_code->cache_timestamp = end_time;
        chomsky3_jit_cache_put(compiler, cache_key, new_code);
    }
    
    *code = new_code;
    return CHOMSKY3_OK;
}

/* The backtracking stack mirrors the interpreter defaults. Each entry saves
 * the resume label, input offset and capture checkpoint. A separate budget
 * on backward jumps and popped frames prevents non-consuming cycles. */
enum {
    JIT_STACK_DEPTH = 1024,
    JIT_WORD_SIZE = sizeof(sljit_sw),
    JIT_FRAME_SIZE = 3 * JIT_WORD_SIZE,
    JIT_RESULT_SLOT = 0,
    JIT_BUDGET_SLOT = JIT_WORD_SIZE,
    JIT_STACK_SIZE_SLOT = 2 * JIT_WORD_SIZE,
    JIT_STACK_BASE = 3 * JIT_WORD_SIZE,
    JIT_LOOP_BUDGET = 1000000
};

enum {
    JIT_INPUT = SLJIT_S0,
    JIT_LENGTH = SLJIT_S1,
    JIT_POS = SLJIT_S2
};

typedef struct jit_fixup {
    struct sljit_jump *jump;
    size_t target;
    struct jit_fixup *next;
} jit_fixup_t;

typedef struct {
    struct sljit_compiler *sljit;
    jit_fixup_t *fixups;
    bool fixup_failed;
    size_t fail;
    size_t no_match;
    size_t loop_limit;
    size_t out_of_memory;
    bool backtracks;
} jit_emitter_t;

static void jit_fixup(jit_emitter_t *emitter, struct sljit_jump *jump, size_t target) {
    if (!jump || emitter->fixup_failed) return;
    jit_fixup_t *fixup = sljit_alloc_memory(emitter->sljit, sizeof(*fixup));
    if (!fixup) {
        emitter->fixup_failed = true;
        return;
    }
    *fixup = (jit_fixup_t){jump, target, emitter->fixups};
    emitter->fixups = fixup;
}

static void jit_fail_if(jit_emitter_t *emitter, sljit_s32 type,
                        sljit_s32 reg, sljit_s32 rhs, sljit_sw value) {
    jit_fixup(emitter, sljit_emit_cmp(emitter->sljit, type, reg, 0, rhs, value),
              emitter->fail);
}

static bool jit_word(unsigned char byte) {
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
           (byte >= '0' && byte <= '9') || byte == '_';
}

static sljit_s32 SLJIT_FUNC jit_word_boundary(const unsigned char *input,
                                              size_t length, size_t pos) {
    return (pos > 0 && jit_word(input[pos - 1])) !=
           (pos < length && jit_word(input[pos]));
}

static sljit_s32 SLJIT_FUNC jit_match_string(const unsigned char *input,
                                             const unsigned char *literal,
                                             size_t length, sljit_s32 icase) {
    if (!icase) return memcmp(input, literal, length) == 0;
    for (size_t i = 0; i < length; i++) {
        unsigned char lhs = input[i], rhs = literal[i];
        if (lhs >= 'A' && lhs <= 'Z') lhs += 'a' - 'A';
        if (rhs >= 'A' && rhs <= 'Z') rhs += 'a' - 'A';
        if (lhs != rhs) return 0;
    }
    return 1;
}

static sljit_s32 SLJIT_FUNC jit_match_class(sljit_s32 ch, const uint8_t *data,
                                           size_t size) {
    /* Same serialized class format and ASCII shorthands as the interpreter. */
    if (size < 4) return 0;
    size_t ranges = (size_t)data[0] | ((size_t)data[1] << 8);
    unsigned flags = (unsigned)data[2] | ((unsigned)data[3] << 8);
    bool member = false;
    for (size_t i = 0; i < ranges && i < (size - 4) / 2; i++) {
        if (ch >= data[4 + i * 2] && ch <= data[5 + i * 2]) {
            member = true;
            break;
        }
    }
    if ((flags & 2) && ch >= '0' && ch <= '9') member = true;
    if ((flags & 4) && jit_word((unsigned char)ch)) member = true;
    if ((flags & 8) && (ch == ' ' || (ch >= '\t' && ch <= '\r'))) member = true;
    return member != ((flags & 1) != 0);
}

static sljit_s32 SLJIT_FUNC jit_save_capture(jit_result_t *result, size_t slot,
                                           size_t pos, size_t stack_size) {
    size_t first = slot & ~(size_t)1;
    if (stack_size) {
        if (result->undo_size == result->undo_capacity) {
            size_t capacity = result->undo_capacity;
            if (capacity > SIZE_MAX / sizeof(*result->undo) / 2) return 0;
            capacity = capacity ? capacity * 2 : 32;
            jit_capture_undo_t *undo = realloc(result->undo, capacity * sizeof(*undo));
            if (!undo) return 0;
            result->undo = undo;
            result->undo_capacity = capacity;
        }
        result->undo[result->undo_size++] =
            (jit_capture_undo_t){first, result->captures[first], result->captures[first + 1]};
    }
    result->captures[slot] = pos;
    if (slot == first) result->captures[first + 1] = SIZE_MAX;
    return 1;
}

static void SLJIT_FUNC jit_restore_captures(jit_result_t *result, size_t checkpoint) {
    while (result->undo_size > checkpoint) {
        const jit_capture_undo_t *undo = &result->undo[--result->undo_size];
        result->captures[undo->slot] = undo->start;
        result->captures[undo->slot + 1] = undo->end;
    }
}

static void jit_emit_budget_check(jit_emitter_t *emitter) {
    struct sljit_compiler *c = emitter->sljit;
    sljit_emit_op2(c, SLJIT_SUB, SLJIT_MEM1(SLJIT_SP), JIT_BUDGET_SLOT,
                   SLJIT_MEM1(SLJIT_SP), JIT_BUDGET_SLOT, SLJIT_IMM, 1);
    jit_fixup(emitter, sljit_emit_cmp(c, SLJIT_EQUAL, SLJIT_MEM1(SLJIT_SP),
              JIT_BUDGET_SLOT, SLJIT_IMM, 0), emitter->loop_limit);
}

static void jit_emit_branch(jit_emitter_t *emitter, size_t pc, size_t target) {
    if (target <= pc) jit_emit_budget_check(emitter);
    jit_fixup(emitter, sljit_emit_jump(emitter->sljit, SLJIT_JUMP), target);
}

static chomsky3_error_t jit_emit_instruction(jit_emitter_t *emitter,
                                            const chomsky3_bytecode_t *bytecode,
                                            size_t pc) {
    struct sljit_compiler *c = emitter->sljit;
    const chomsky3_instruction_t *inst = &bytecode->instructions[pc];
    uint32_t first = inst->operand1, second = inst->operand2;
    size_t count = bytecode->header.num_instructions;
    struct sljit_jump *at_edge;
    const uint8_t *data = bytecode->data;

    switch (inst->opcode) {
    case CHOMSKY3_OP_CHAR:
    case CHOMSKY3_OP_CHAR_RANGE:
    case CHOMSKY3_OP_CHAR_CLASS:
    case CHOMSKY3_OP_ANY:
    case CHOMSKY3_OP_ANY_NL:
        jit_fail_if(emitter, SLJIT_GREATER_EQUAL, JIT_POS, JIT_LENGTH, 0);
        if (inst->opcode == CHOMSKY3_OP_CHAR_CLASS) {
            if (first > bytecode->header.data_size ||
                second > bytecode->header.data_size - first)
                return CHOMSKY3_ERROR_COMPILATION_FAILED;
            sljit_emit_op1(c, SLJIT_MOV_U8, SLJIT_R0, 0,
                           SLJIT_MEM2(JIT_INPUT, JIT_POS), 0);
            sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R1, 0, SLJIT_IMM,
                           data ? (sljit_sw)(uintptr_t)(data + first) : 0);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R2, 0, SLJIT_IMM, second);
            sljit_emit_icall(c, SLJIT_CALL, SLJIT_ARGS3(32, 32, P, W), SLJIT_IMM,
                            SLJIT_FUNC_ADDR(jit_match_class));
            jit_fail_if(emitter, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, SLJIT_IMM, 0);
        } else if (inst->opcode == CHOMSKY3_OP_CHAR ||
                   inst->opcode == CHOMSKY3_OP_CHAR_RANGE ||
                   (inst->opcode == CHOMSKY3_OP_ANY && first)) {
            sljit_emit_op1(c, CHAR_MIN < 0 ? SLJIT_MOV_S8 : SLJIT_MOV_U8,
                           SLJIT_R0, 0, SLJIT_MEM2(JIT_INPUT, JIT_POS), 0);
            if (inst->opcode == CHOMSKY3_OP_CHAR) {
                jit_fail_if(emitter, SLJIT_NOT_EQUAL, SLJIT_R0, SLJIT_IMM, (char)first);
            } else if (inst->opcode == CHOMSKY3_OP_CHAR_RANGE) {
                jit_fail_if(emitter, SLJIT_SIG_LESS, SLJIT_R0, SLJIT_IMM, (char)first);
                jit_fail_if(emitter, SLJIT_SIG_GREATER, SLJIT_R0, SLJIT_IMM, (char)second);
            } else {
                jit_fail_if(emitter, SLJIT_EQUAL, SLJIT_R0, SLJIT_IMM, '\n');
            }
        }
        sljit_emit_op2(c, SLJIT_ADD, JIT_POS, 0, JIT_POS, 0, SLJIT_IMM, 1);
        break;

    case CHOMSKY3_OP_STRING:
    case CHOMSKY3_OP_STRING_ICASE:
        if (first > bytecode->header.data_size ||
            second > bytecode->header.data_size - first)
            return CHOMSKY3_ERROR_COMPILATION_FAILED;
        if (!second) break;
        sljit_emit_op2(c, SLJIT_SUB, SLJIT_R0, 0, JIT_LENGTH, 0, JIT_POS, 0);
        jit_fail_if(emitter, SLJIT_LESS, SLJIT_R0, SLJIT_IMM, second);
        sljit_emit_op2(c, SLJIT_ADD, SLJIT_R0, 0, JIT_INPUT, 0, JIT_POS, 0);
        sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R1, 0, SLJIT_IMM,
                       (sljit_sw)(uintptr_t)(data + first));
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_R2, 0, SLJIT_IMM, second);
        sljit_emit_op1(c, SLJIT_MOV32, SLJIT_R3, 0, SLJIT_IMM,
                       inst->opcode == CHOMSKY3_OP_STRING_ICASE);
        sljit_emit_icall(c, SLJIT_CALL, SLJIT_ARGS4(32, P, P, W, 32), SLJIT_IMM,
                        SLJIT_FUNC_ADDR(jit_match_string));
        jit_fail_if(emitter, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, SLJIT_IMM, 0);
        sljit_emit_op2(c, SLJIT_ADD, JIT_POS, 0, JIT_POS, 0, SLJIT_IMM, second);
        break;

    case CHOMSKY3_OP_JUMP:
        if (first >= count) return CHOMSKY3_ERROR_COMPILATION_FAILED;
        jit_emit_branch(emitter, pc, first);
        break;

    case CHOMSKY3_OP_SPLIT:
        if (first >= count || second >= count) return CHOMSKY3_ERROR_COMPILATION_FAILED;
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_R0, 0,
                       SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT);
        jit_fail_if(emitter, SLJIT_GREATER_EQUAL, SLJIT_R0, SLJIT_IMM,
                    JIT_STACK_DEPTH * JIT_FRAME_SIZE);
        sljit_get_local_base(c, SLJIT_R1, 0, JIT_STACK_BASE);
        sljit_emit_op2(c, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
        jit_fixup(emitter, sljit_emit_op_addr(c, SLJIT_MOV_ADDR, SLJIT_R2, 0), second);
        sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_MEM1(SLJIT_R1), 0, SLJIT_R2, 0);
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_R1), JIT_WORD_SIZE, JIT_POS, 0);
        if (bytecode->header.num_captures) {
            sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R2, 0,
                           SLJIT_MEM1(SLJIT_SP), JIT_RESULT_SLOT);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R2, 0, SLJIT_MEM1(SLJIT_R2),
                           offsetof(jit_result_t, undo_size));
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_R1), JIT_WORD_SIZE * 2, SLJIT_R2, 0);
        }
        sljit_emit_op2(c, SLJIT_ADD, SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT,
                       SLJIT_R0, 0, SLJIT_IMM, JIT_FRAME_SIZE);
        jit_emit_branch(emitter, pc, first);
        break;

    case CHOMSKY3_OP_MATCH:
        sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R0, 0,
                       SLJIT_MEM1(SLJIT_SP), JIT_RESULT_SLOT);
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_R0), offsetof(jit_result_t, end),
                       JIT_POS, 0);
        sljit_emit_return(c, SLJIT_MOV32, SLJIT_IMM, 1);
        break;

    case CHOMSKY3_OP_FAIL:
        jit_fixup(emitter, sljit_emit_jump(c, SLJIT_JUMP), emitter->fail);
        break;

    case CHOMSKY3_OP_ANCHOR_START:
        jit_fail_if(emitter, SLJIT_NOT_EQUAL, JIT_POS, SLJIT_IMM, 0);
        break;

    case CHOMSKY3_OP_ANCHOR_END:
        jit_fail_if(emitter, SLJIT_NOT_EQUAL, JIT_POS, JIT_LENGTH, 0);
        break;

    case CHOMSKY3_OP_ANCHOR_LINE_START:
    case CHOMSKY3_OP_ANCHOR_LINE_END:
        if (inst->opcode == CHOMSKY3_OP_ANCHOR_LINE_START) {
            at_edge = sljit_emit_cmp(c, SLJIT_EQUAL, JIT_POS, 0, SLJIT_IMM, 0);
            sljit_emit_op2(c, SLJIT_SUB, SLJIT_R0, 0, JIT_POS, 0, SLJIT_IMM, 1);
        } else {
            at_edge = sljit_emit_cmp(c, SLJIT_EQUAL, JIT_POS, 0, JIT_LENGTH, 0);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R0, 0, JIT_POS, 0);
        }
        sljit_emit_op1(c, SLJIT_MOV_U8, SLJIT_R0, 0, SLJIT_MEM2(JIT_INPUT, SLJIT_R0), 0);
        jit_fail_if(emitter, SLJIT_NOT_EQUAL, SLJIT_R0, SLJIT_IMM, '\n');
        jit_fixup(emitter, at_edge, pc + 1);
        break;

    case CHOMSKY3_OP_ANCHOR_WORD:
    case CHOMSKY3_OP_ANCHOR_NWORD:
        sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R0, 0, JIT_INPUT, 0);
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_R1, 0, JIT_LENGTH, 0);
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_R2, 0, JIT_POS, 0);
        sljit_emit_icall(c, SLJIT_CALL, SLJIT_ARGS3(32, P, W, W), SLJIT_IMM,
                        SLJIT_FUNC_ADDR(jit_word_boundary));
        jit_fail_if(emitter, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, SLJIT_IMM,
                    inst->opcode == CHOMSKY3_OP_ANCHOR_NWORD);
        break;

    case CHOMSKY3_OP_SAVE_START:
    case CHOMSKY3_OP_SAVE_END: {
        if (first >= bytecode->header.num_captures) break;
        size_t slot = (size_t)first * 2 + (inst->opcode == CHOMSKY3_OP_SAVE_END);
        sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R0, 0,
                       SLJIT_MEM1(SLJIT_SP), JIT_RESULT_SLOT);
        if (emitter->backtracks) {
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, slot);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R2, 0, JIT_POS, 0);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R3, 0,
                           SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT);
            sljit_emit_icall(c, SLJIT_CALL, SLJIT_ARGS4(32, P, W, W, W), SLJIT_IMM,
                            SLJIT_FUNC_ADDR(jit_save_capture));
            jit_fixup(emitter, sljit_emit_cmp(c, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, 0,
                      SLJIT_IMM, 0), emitter->out_of_memory);
        } else {
            sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R0),
                           offsetof(jit_result_t, captures));
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_R0), slot * JIT_WORD_SIZE,
                           JIT_POS, 0);
            if (inst->opcode == CHOMSKY3_OP_SAVE_START)
                sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_R0), (slot + 1) * JIT_WORD_SIZE,
                               SLJIT_IMM, -1);
        }
        break;
    }

    case CHOMSKY3_OP_NOP:
    case CHOMSKY3_OP_DEBUG:
    case CHOMSKY3_OP_CHECKPOINT:
        break;

    default:
        /* Backreferences, lookarounds, optimized repeats and unknown opcodes
         * require interpreter fallback; do not publish partial code. */
        return CHOMSKY3_ERROR_JIT_UNSUPPORTED_FEATURE;
    }
    return CHOMSKY3_OK;
}

static chomsky3_error_t jit_compile_bytecode(chomsky3_jit_compiler_t *compiler,
                                            jit_code_t *code) {
    const chomsky3_bytecode_t *bytecode = &code->bytecode;
    size_t count = bytecode->header.num_instructions;
    size_t captures = bytecode->header.num_captures;
    if (count > SIZE_MAX / sizeof(struct sljit_label *) - 4 ||
        captures > (size_t)PTRDIFF_MAX / (2 * JIT_WORD_SIZE))
        return CHOMSKY3_ERROR_COMPILE_TOO_LARGE;

    bool backtracks = false;
    for (size_t pc = 0; pc < count; pc++) {
        if (bytecode->instructions[pc].opcode == CHOMSKY3_OP_SPLIT) {
            backtracks = true;
            break;
        }
    }
    if (backtracks && compiler->config.stack_size < JIT_STACK_BASE + JIT_STACK_DEPTH * JIT_FRAME_SIZE)
        return CHOMSKY3_ERROR_JIT_UNSUPPORTED_FEATURE;

    struct sljit_compiler *c = sljit_create_compiler(NULL);
    if (!c) return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    struct sljit_label **labels = calloc(count + 4, sizeof(*labels));
    if (!labels) {
        sljit_free_compiler(c);
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    jit_emitter_t emitter = {.sljit = c, .no_match = count,
                            .fail = count + 1, .loop_limit = count + 2,
                            .out_of_memory = count + 3, .backtracks = backtracks};
    sljit_emit_enter(c, 0, SLJIT_ARGS4(32, P, W, W, P_R), 4, 3,
                     backtracks ? JIT_STACK_BASE + JIT_STACK_DEPTH * JIT_FRAME_SIZE
                                : JIT_STACK_BASE);
    jit_fixup(&emitter, sljit_emit_cmp(c, SLJIT_GREATER, JIT_POS, 0, JIT_LENGTH, 0),
              emitter.no_match);
    sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_MEM1(SLJIT_SP), JIT_RESULT_SLOT, SLJIT_R3, 0);
    sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_SP), JIT_BUDGET_SLOT,
                   SLJIT_IMM, JIT_LOOP_BUDGET);
    if (backtracks)
        sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT, SLJIT_IMM, 0);

    chomsky3_error_t err = CHOMSKY3_OK;
    for (size_t pc = 0; pc < count && err == CHOMSKY3_OK; pc++) {
        labels[pc] = sljit_emit_label(c);
        err = jit_emit_instruction(&emitter, bytecode, pc);
    }
    if (err == CHOMSKY3_OK) {
        labels[emitter.no_match] = sljit_emit_label(c);
        if (!backtracks) labels[emitter.fail] = labels[emitter.no_match];
        sljit_emit_return(c, SLJIT_MOV32, SLJIT_IMM, 0);
        if (backtracks) {
            labels[emitter.fail] = sljit_emit_label(c);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_R0, 0,
                           SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT);
            jit_fixup(&emitter, sljit_emit_cmp(c, SLJIT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0),
                      emitter.no_match);
            jit_emit_budget_check(&emitter);
            sljit_emit_op2(c, SLJIT_SUB, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, JIT_FRAME_SIZE);
            sljit_emit_op1(c, SLJIT_MOV, SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT, SLJIT_R0, 0);
            sljit_get_local_base(c, SLJIT_R1, 0, JIT_STACK_BASE);
            sljit_emit_op2(c, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
            sljit_emit_op1(c, SLJIT_MOV, JIT_POS, 0, SLJIT_MEM1(SLJIT_R1), JIT_WORD_SIZE);
            if (captures) {
                sljit_emit_op1(c, SLJIT_MOV_P, SLJIT_R0, 0,
                               SLJIT_MEM1(SLJIT_SP), JIT_RESULT_SLOT);
                sljit_emit_op1(c, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM1(SLJIT_R1), JIT_WORD_SIZE * 2);
                sljit_emit_icall(c, SLJIT_CALL, SLJIT_ARGS2V(P, W), SLJIT_IMM,
                                SLJIT_FUNC_ADDR(jit_restore_captures));
                sljit_emit_op1(c, SLJIT_MOV, SLJIT_R0, 0,
                               SLJIT_MEM1(SLJIT_SP), JIT_STACK_SIZE_SLOT);
                sljit_get_local_base(c, SLJIT_R1, 0, JIT_STACK_BASE);
                sljit_emit_op2(c, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
            }
            sljit_emit_ijump(c, SLJIT_JUMP, SLJIT_MEM1(SLJIT_R1), 0);
        }
        labels[emitter.loop_limit] = sljit_emit_label(c);
        sljit_emit_return(c, SLJIT_MOV32, SLJIT_IMM, -CHOMSKY3_ERROR_LIMIT_COMPLEXITY);
        labels[emitter.out_of_memory] = sljit_emit_label(c);
        sljit_emit_return(c, SLJIT_MOV32, SLJIT_IMM, -CHOMSKY3_ERROR_OUT_OF_MEMORY);

        if (emitter.fixup_failed || sljit_get_compiler_error(c) != SLJIT_SUCCESS) {
            err = CHOMSKY3_ERROR_COMPILATION_FAILED;
        } else {
            for (jit_fixup_t *fixup = emitter.fixups; fixup; fixup = fixup->next)
                sljit_set_label(fixup->jump, labels[fixup->target]);
            code->public_code.code_ptr = sljit_generate_code(c, 0, NULL);
            code->public_code.code_size = sljit_get_generated_code_size(c);
            if (!code->public_code.code_ptr)
                err = CHOMSKY3_ERROR_COMPILATION_FAILED;
            else if (compiler->config.max_code_size &&
                     code->public_code.code_size > compiler->config.max_code_size)
                err = CHOMSKY3_ERROR_COMPILE_TOO_LARGE;
        }
    }
    free(labels);
    sljit_free_compiler(c);
    code->public_code.func = jit_entry;
    return err;
}

/* ========================================================================
 * Execution
 * ======================================================================== */

/* SLJIT supports four ABI arguments. The public ABI adapter takes the code
 * object in its context parameter and packages the native result arguments. */
static int jit_run(const chomsky3_jit_code_t *code, const char *input, size_t length,
                   size_t offset, jit_result_t *result, size_t slots) {
    for (size_t i = 0; i < slots; i++) result->captures[i] = SIZE_MAX;
    union { void *ptr; jit_native_func_t fn; } entry = {.ptr = code->code_ptr};
    int matched = entry.fn(input, length, offset, result);
    free(result->undo);
    if (matched > 0) {
        for (size_t i = 0; i < slots; i += 2) {
            size_t start = result->captures[i], end = result->captures[i + 1];
            if (start == SIZE_MAX || end == SIZE_MAX || end < start)
                result->captures[i] = result->captures[i + 1] = SIZE_MAX;
        }
    }
    return matched;
}

static int jit_entry(const char *input, size_t length, size_t offset,
                     size_t *match_start, size_t *match_end, size_t *captures,
                     size_t num_captures, void *context) {
    const jit_code_t *code = context;
    if (!code || !code->public_code.code_ptr || !input || !match_start || !match_end ||
        (!captures && num_captures))
        return -CHOMSKY3_ERROR_INVALID_ARGUMENT;
    if (offset > length) return 0;

    size_t slots = (size_t)code->bytecode.header.num_captures * 2;
    size_t local[8];
    size_t *positions = slots <= sizeof(local) / sizeof(*local) ?
                        local : malloc(slots * sizeof(*positions));
    if (!positions) return -CHOMSKY3_ERROR_OUT_OF_MEMORY;
    jit_result_t result = {.captures = positions};
    int matched = jit_run(&code->public_code, input, length, offset, &result, slots);
    if (matched > 0) {
        *match_start = offset;
        *match_end = result.end;
        for (size_t i = 0; i < num_captures; i++)
            captures[i] = i < slots ? positions[i] : SIZE_MAX;
    }
    if (positions != local) free(positions);
    return matched;
}

chomsky3_error_t chomsky3_jit_execute(
    const chomsky3_jit_code_t *code,
    const char *input,
    size_t length,
    size_t offset,
    chomsky3_match_t **match
) {
    return chomsky3_jit_execute_captures(code, input, length, offset, NULL, 0, match);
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
    if (!match) return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    *match = NULL;
    if (!code || code->func != jit_entry || !code->code_ptr || !input ||
        (!captures && num_captures))
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    if (offset > length) return CHOMSKY3_OK;

    size_t groups = ((const jit_code_t *)code)->bytecode.header.num_captures;
    size_t slots = groups * 2;
    size_t local[8];
    size_t *positions = slots <= sizeof(local) / sizeof(*local) ?
                        local : malloc(slots * sizeof(*positions));
    if (!positions) return CHOMSKY3_ERROR_OUT_OF_MEMORY;

    jit_result_t result = {.captures = positions};
    int matched = jit_run(code, input, length, offset, &result, slots);
    if (matched <= 0) {
        if (positions != local) free(positions);
        return matched == 0 ? CHOMSKY3_OK : (chomsky3_error_t)-matched;
    }

    chomsky3_match_t *m = calloc(1, sizeof(*m));
    if (m && groups) {
        m->groups = calloc(groups, sizeof(*m->groups));
        if (!m->groups) {
            free(m);
            m = NULL;
        }
    }
    if (!m) {
        if (positions != local) free(positions);
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }

    m->start = input + offset;
    m->end = input + result.end;
    m->length = result.end - offset;
    m->num_groups = groups;
    for (size_t i = 0; i < groups; i++) {
        size_t start = positions[i * 2], end = positions[i * 2 + 1];
        if (start != SIZE_MAX) {
            m->groups[i].start = input + start;
            m->groups[i].end = input + end;
            m->groups[i].length = end - start;
        }
    }
    for (size_t i = 0; i < num_captures; i++)
        captures[i] = i < slots ? positions[i] : SIZE_MAX;
    if (positions != local) free(positions);
    *match = m;
    return CHOMSKY3_OK;
}

/* ========================================================================
 * Code Management
 * ======================================================================== */

static void jit_destroy_code(chomsky3_jit_code_t *code) {
    if (!code) return;
    
    if (code->code_ptr) {
        sljit_free_code(code->code_ptr, NULL);
    }
    
    if (code->debug_info) {
        chomsky3_free(code->debug_info);
    }
    
    if (code->cache_key) {
        chomsky3_free(code->cache_key);
    }
    jit_code_t *native = (jit_code_t *)code;
    free(native->bytecode.instructions);
    free(native->bytecode.data);
    free(native);
}

void chomsky3_jit_code_free(chomsky3_jit_code_t *code) {
    /* Each cache hit gives the caller its own reference. */
    chomsky3_jit_code_unref(code);
}

void chomsky3_jit_code_ref(chomsky3_jit_code_t *code) {
    if (code) {
        code->ref_count++;
    }
}

void chomsky3_jit_code_unref(chomsky3_jit_code_t *code) {
    if (!code) return;
    
    code->ref_count--;
    if (code->ref_count <= 0) {
        jit_destroy_code(code);
    }
}

/* ========================================================================
 * Code Cache
 * ======================================================================== */

chomsky3_error_t chomsky3_jit_cache_enable(
    chomsky3_jit_compiler_t *compiler,
    chomsky3_jit_cache_policy_t policy,
    size_t cache_size,
    const char *cache_dir
) {
    if (!compiler) return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    
    if (!compiler->cache) {
        compiler->cache = chomsky3_malloc(sizeof(*compiler->cache));
        if (!compiler->cache) {
            return CHOMSKY3_ERROR_OUT_OF_MEMORY;
        }
        memset(compiler->cache, 0, sizeof(*compiler->cache));
    }
    
    compiler->cache->policy = policy;
    compiler->cache->max_size = cache_size;
    
    if (cache_dir) {
        if (compiler->cache->cache_dir) {
            chomsky3_free(compiler->cache->cache_dir);
        }
        compiler->cache->cache_dir = chomsky3_strdup(cache_dir);
    }
    
    return CHOMSKY3_OK;
}

void chomsky3_jit_cache_disable(chomsky3_jit_compiler_t *compiler) {
    if (!compiler || !compiler->cache) return;
    
    chomsky3_jit_cache_clear(compiler);
    
    if (compiler->cache->cache_dir) {
        chomsky3_free(compiler->cache->cache_dir);
    }
    
    chomsky3_free(compiler->cache);
    compiler->cache = NULL;
}

chomsky3_error_t chomsky3_jit_cache_clear(chomsky3_jit_compiler_t *compiler) {
    if (!compiler || !compiler->cache) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    
    chomsky3_jit_cache_entry_t *entry = compiler->cache->head;
    while (entry) {
        chomsky3_jit_cache_entry_t *next = entry->next;
        
        chomsky3_free(entry->key);
        if (entry->code) chomsky3_jit_code_unref(entry->code);
        chomsky3_free(entry);
        
        entry = next;
    }
    
    compiler->cache->head = NULL;
    compiler->cache->tail = NULL;
    compiler->cache->count = 0;
    compiler->cache->total_size = 0;
    
    return CHOMSKY3_OK;
}

chomsky3_error_t chomsky3_jit_cache_get(
    chomsky3_jit_compiler_t *compiler,
    const char *cache_key,
    chomsky3_jit_code_t **code
) {
    if (!compiler || !compiler->cache || !cache_key || !code) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    
    chomsky3_jit_cache_entry_t *entry = compiler->cache->head;
    while (entry) {
        if (entry->key && strcmp(entry->key, cache_key) == 0) {
            *code = entry->code;
            chomsky3_jit_code_ref(entry->code);
            entry->access_count++;
            return CHOMSKY3_OK;
        }
        entry = entry->next;
    }
    
    *code = NULL;
    return CHOMSKY3_OK;
}

chomsky3_error_t chomsky3_jit_cache_put(
    chomsky3_jit_compiler_t *compiler,
    const char *cache_key,
    const chomsky3_jit_code_t *code
) {
    if (!compiler || !compiler->cache || !cache_key || !code) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    
    /* Check if already cached */
    chomsky3_jit_code_t *existing = NULL;
    if (chomsky3_jit_cache_get(compiler, cache_key, &existing) == CHOMSKY3_OK && existing) {
        chomsky3_jit_code_unref(existing);
        return CHOMSKY3_OK;
    }
    
    /* Create new entry */
    chomsky3_jit_cache_entry_t *entry = chomsky3_malloc(sizeof(*entry));
    if (!entry) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    
    entry->key = chomsky3_strdup(cache_key);
    if (!entry->key) {
        chomsky3_free(entry);
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }
    entry->code = (chomsky3_jit_code_t *)code;
    chomsky3_jit_code_ref(entry->code);
    entry->timestamp = get_time_ns();
    entry->access_count = 0;
    entry->next = NULL;
    entry->prev = compiler->cache->tail;
    
    if (compiler->cache->tail) {
        compiler->cache->tail->next = entry;
    } else {
        compiler->cache->head = entry;
    }
    compiler->cache->tail = entry;
    
    compiler->cache->count++;
    compiler->cache->total_size += code->code_size;
    
    /* Evict if over size limit */
    while (compiler->cache->total_size > compiler->cache->max_size && compiler->cache->head) {
        chomsky3_jit_cache_entry_t *evict = compiler->cache->head;
        compiler->cache->head = evict->next;
        if (compiler->cache->head) {
            compiler->cache->head->prev = NULL;
        } else {
            compiler->cache->tail = NULL;
        }
        
        compiler->cache->total_size -= evict->code->code_size;
        compiler->cache->count--;
        
        chomsky3_free(evict->key);
        chomsky3_jit_code_unref(evict->code);
        chomsky3_free(evict);
    }
    
    return CHOMSKY3_OK;
}

static bool jit_same_bytecode(const chomsky3_bytecode_t *lhs, const chomsky3_bytecode_t *rhs) {
    if (lhs->header.num_instructions != rhs->header.num_instructions ||
        lhs->header.num_captures != rhs->header.num_captures ||
        lhs->header.data_size != rhs->header.data_size)
        return false;
    for (size_t i = 0; i < lhs->header.num_instructions; i++) {
        const chomsky3_instruction_t *a = &lhs->instructions[i], *b = &rhs->instructions[i];
        if (a->opcode != b->opcode || a->operand1 != b->operand1 ||
            a->operand2 != b->operand2 || a->operand3 != b->operand3)
            return false;
    }
    return !lhs->header.data_size || !memcmp(lhs->data, rhs->data, lhs->header.data_size);
}

static uint64_t jit_hash_word(uint64_t hash, uint32_t word) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        hash = (hash ^ ((word >> shift) & 0xff)) * UINT64_C(1099511628211);
    return hash;
}

chomsky3_error_t chomsky3_jit_cache_key(
    const chomsky3_bytecode_t *bytecode,
    chomsky3_jit_flags_t flags,
    chomsky3_jit_opt_level_t opt_level,
    char *output,
    size_t output_size)
{
    if (!bytecode || !output || !output_size ||
        (bytecode->header.num_instructions && !bytecode->instructions) ||
        (bytecode->header.data_size && !bytecode->data)) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }
    if (output_size < 17) return CHOMSKY3_ERROR_BUFFER_TOO_SMALL;

    /* FNV-1a is just a lookup key; compilation compares the full image on hit. */
    uint64_t hash = UINT64_C(14695981039346656037);
    hash = jit_hash_word(hash, flags);
    hash = jit_hash_word(hash, opt_level);
    hash = jit_hash_word(hash, bytecode->header.num_instructions);
    hash = jit_hash_word(hash, bytecode->header.num_captures);
    hash = jit_hash_word(hash, bytecode->header.data_size);
    for (size_t i = 0; i < bytecode->header.num_instructions; i++) {
        const chomsky3_instruction_t *inst = &bytecode->instructions[i];
        hash = jit_hash_word(hash, inst->opcode);
        hash = jit_hash_word(hash, inst->operand1);
        hash = jit_hash_word(hash, inst->operand2);
        hash = jit_hash_word(hash, inst->operand3);
    }
    for (size_t i = 0; i < bytecode->header.data_size; i++)
        hash = (hash ^ bytecode->data[i]) * UINT64_C(1099511628211);
    snprintf(output, output_size, "%016" PRIx64, hash);
    return CHOMSKY3_OK;
}

void chomsky3_jit_get_stats(
    const chomsky3_jit_compiler_t *compiler,
    chomsky3_jit_stats_t *stats)
{
    if (!compiler || !stats) {
        return;
    }
    *stats = compiler->stats;
    if (stats->total_compilations)
        stats->avg_compile_time_ms = (float)stats->total_compile_time_ns /
                                     (1000000.0f * (float)stats->total_compilations);
}

void chomsky3_jit_reset_stats(chomsky3_jit_compiler_t *compiler)
{
    if (compiler) memset(&compiler->stats, 0, sizeof(compiler->stats));
}

static uint64_t get_time_ns(void) {
    return (uint64_t)((double)clock() * 1000000000.0 / (double)CLOCKS_PER_SEC);
}
