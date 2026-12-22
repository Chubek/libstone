// src/vm/interpreter.c - Backtracking interpreter for libchomsky3 bytecode

#include "chomsky3/bytecode.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHOMSKY3_BYTECODE_MAGIC 0x43484F4D

#ifndef CHOMSKY3_SUCCESS
#define CHOMSKY3_SUCCESS CHOMSKY3_OK
#endif

#ifndef CHOMSKY3_ERROR_NO_MATCH
#define CHOMSKY3_ERROR_NO_MATCH CHOMSKY3_ERR_NO_MATCH
#endif

#ifndef CHOMSKY3_ERROR_INVALID_BYTECODE
#define CHOMSKY3_ERROR_INVALID_BYTECODE CHOMSKY3_ERR_INVALID_BYTECODE
#endif

#ifndef CHOMSKY3_ERROR_RESOURCE_LIMIT
#define CHOMSKY3_ERROR_RESOURCE_LIMIT CHOMSKY3_ERROR_LIMIT_COMPLEXITY
#endif

#ifndef CHOMSKY3_OP_ANY_CHAR
#define CHOMSKY3_OP_ANY_CHAR CHOMSKY3_OP_ANY
#endif

#ifndef CHOMSKY3_OP_ANCHOR_WORD_BOUNDARY
#define CHOMSKY3_OP_ANCHOR_WORD_BOUNDARY CHOMSKY3_OP_ANCHOR_WORD
#endif

typedef struct {
    chomsky3_vm_stats_t stats;
} vm_runtime_state_t;

typedef struct {
    const char *start;
    const char *end;
} vm_capture_t;

typedef struct {
    uint32_t group;
    vm_capture_t previous;
} vm_capture_undo_t;

/* Backtracking stack frame. */
typedef struct {
    uint32_t pc;
    const char *input_pos;
    size_t capture_checkpoint;
} vm_stack_frame_t;

/* Internal execution context. */
typedef struct {
    const chomsky3_bytecode_t *bytecode;
    const char *input_start;
    const char *input_pos;
    const char *input_end;
    chomsky3_vm_limits_t limits;
    chomsky3_vm_mode_t mode;

    vm_stack_frame_t *stack;
    uint32_t stack_size;
    uint32_t stack_capacity;

    vm_capture_t *captures;
    uint32_t num_captures;
    vm_capture_undo_t *capture_undo;
    size_t capture_undo_size;
    size_t capture_undo_capacity;
    chomsky3_error_t error;

    uint64_t step_count;
    uint64_t backtrack_count;

    uint32_t pc;
    bool matched;
} vm_exec_context_t;

/* Evaluate an assertion without advancing the caller's input position.
 * Only a successful positive lookahead publishes its captures. */
static bool vm_run_lookahead(vm_exec_context_t *ctx,
                             const chomsky3_instruction_t *assertion,
                             const char *pos);

static bool vm_exec_instruction(vm_exec_context_t *ctx);
static bool vm_push_frame(vm_exec_context_t *ctx, uint32_t pc, const char *pos);
static bool vm_pop_frame(vm_exec_context_t *ctx);
static bool vm_check_limits(const vm_exec_context_t *ctx);

static bool vm_init_context(vm_exec_context_t *ctx,
                           const chomsky3_bytecode_t *bytecode,
                           const char *input,
                           size_t input_length,
                           const chomsky3_vm_limits_t *limits,
                           chomsky3_vm_mode_t mode)
{
    memset(ctx, 0, sizeof(*ctx));

    ctx->bytecode = bytecode;
    ctx->input_start = input ? input : "";
    ctx->input_pos = ctx->input_start;
    ctx->input_end = ctx->input_start + (input_length > 0 ? input_length : 0);
    ctx->mode = mode;
    ctx->limits = limits ? *limits : (chomsky3_vm_limits_t){0, 0, 0, 0};

    ctx->stack_capacity = (ctx->limits.max_stack_depth > 0) ? (uint32_t)ctx->limits.max_stack_depth : 1024;
    ctx->stack = calloc(ctx->stack_capacity, sizeof(vm_stack_frame_t));
    if (!ctx->stack) {
        return false;
    }

    ctx->num_captures = bytecode->header.num_captures;
    if (ctx->num_captures > 0) {
        ctx->captures = calloc(ctx->num_captures, sizeof(vm_capture_t));
        if (!ctx->captures) {
            free(ctx->stack);
            return false;
        }
    }

    ctx->pc = 0;
    ctx->matched = false;
    return true;
}

static void vm_cleanup_context(vm_exec_context_t *ctx)
{
    free(ctx->stack);
    free(ctx->captures);
    free(ctx->capture_undo);
}

/* Log the previous capture only while an alternative or assertion can undo
 * the write. Frames store a log index rather than duplicating every group. */
static bool vm_save_capture(vm_exec_context_t *ctx, uint32_t group,
                            const char *pos, bool starting, bool reversible)
{
    if (group >= ctx->num_captures) {
        return true;
    }

    vm_capture_t *capture = &ctx->captures[group];
    if (reversible) {
        if (ctx->capture_undo_size == ctx->capture_undo_capacity) {
            size_t capacity = ctx->capture_undo_capacity;
            if (capacity > SIZE_MAX / sizeof(*ctx->capture_undo) / 2) {
                ctx->error = CHOMSKY3_ERROR_OUT_OF_MEMORY;
                return false;
            }
            capacity = capacity ? capacity * 2 : 32;
            vm_capture_undo_t *undo = realloc(ctx->capture_undo,
                                              capacity * sizeof(*undo));
            if (!undo) {
                ctx->error = CHOMSKY3_ERROR_OUT_OF_MEMORY;
                return false;
            }
            ctx->capture_undo = undo;
            ctx->capture_undo_capacity = capacity;
        }
        ctx->capture_undo[ctx->capture_undo_size++] =
            (vm_capture_undo_t){group, *capture};
    }

    if (starting) {
        *capture = (vm_capture_t){pos, NULL};
    } else {
        capture->end = pos;
    }
    return true;
}

static void vm_restore_captures(vm_exec_context_t *ctx, size_t checkpoint)
{
    while (ctx->capture_undo_size > checkpoint) {
        const vm_capture_undo_t *undo = &ctx->capture_undo[--ctx->capture_undo_size];
        ctx->captures[undo->group] = undo->previous;
    }
}

static bool vm_match_backref(const vm_exec_context_t *ctx, uint32_t group,
                             const char **pos)
{
    if (group >= ctx->num_captures) {
        return false;
    }
    const vm_capture_t *capture = &ctx->captures[group];
    if (!capture->start || !capture->end || capture->end < capture->start) {
        return false;
    }
    size_t length = (size_t)(capture->end - capture->start);
    if (length > (size_t)(ctx->input_end - *pos) ||
        memcmp(*pos, capture->start, length) != 0) {
        return false;
    }
    *pos += length;
    return true;
}

static bool vm_is_word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

/* Match one character against a serialized character class.
 *
 * Data layout: [num_ranges:u16le][flags:u16le][lo:u8 hi:u8]...
 * Flags: 0x01 negated, 0x02 \d, 0x04 \w, 0x08 \s (membership OR'd with
 * the ranges; negation applies to the union). */
#define VM_CLASS_FLAG_NEGATED 0x01
#define VM_CLASS_FLAG_DIGIT   0x02
#define VM_CLASS_FLAG_WORD    0x04
#define VM_CLASS_FLAG_SPACE   0x08

static bool vm_match_char_class(unsigned char ch, const uint8_t *class_data, uint32_t class_size)
{
    if (class_size < 4) {
        return false;
    }

    uint32_t num_ranges = (uint32_t)class_data[0] | ((uint32_t)class_data[1] << 8);
    uint32_t flags = (uint32_t)class_data[2] | ((uint32_t)class_data[3] << 8);

    bool member = false;

    const uint8_t *ranges = class_data + 4;
    for (uint32_t i = 0; i < num_ranges; i++) {
        if (4 + i * 2 + 1 >= class_size) {
            break;
        }
        if (ch >= ranges[i * 2] && ch <= ranges[i * 2 + 1]) {
            member = true;
            break;
        }
    }

    if (!member && (flags & VM_CLASS_FLAG_DIGIT)) {
        member = ch >= '0' && ch <= '9';
    }
    if (!member && (flags & VM_CLASS_FLAG_WORD)) {
        member = vm_is_word_char((char)ch);
    }
    if (!member && (flags & VM_CLASS_FLAG_SPACE)) {
        member = ch == ' ' || ch == '\t' || ch == '\n' ||
                 ch == '\r' || ch == '\f' || ch == '\v';
    }

    if (flags & VM_CLASS_FLAG_NEGATED) {
        member = !member;
    }

    return member;
}

static chomsky3_error_t vm_execute_internal(const chomsky3_bytecode_t *bytecode,
                                          const char *input,
                                          size_t input_length,
                                          const chomsky3_vm_limits_t *limits,
                                          chomsky3_vm_mode_t mode,
                                          chomsky3_match_t **match)
{
    chomsky3_error_t result = CHOMSKY3_ERROR_NO_MATCH;
    vm_exec_context_t ctx;

    if (!vm_init_context(&ctx, bytecode, input, input_length, limits, mode)) {
        return CHOMSKY3_ERROR_OUT_OF_MEMORY;
    }

    while (ctx.pc < ctx.bytecode->header.num_instructions) {
        if (!vm_check_limits(&ctx)) {
            result = CHOMSKY3_ERROR_RESOURCE_LIMIT;
            break;
        }

        if (!vm_exec_instruction(&ctx)) {
            if (ctx.error != CHOMSKY3_OK) {
                result = ctx.error;
                break;
            }
            if (ctx.stack_size == 0) {
                result = CHOMSKY3_ERROR_NO_MATCH;
                break;
            }

            if (!vm_pop_frame(&ctx)) {
                result = CHOMSKY3_ERROR_INTERNAL;
                break;
            }

            ctx.backtrack_count++;
            continue;
        }

        if (ctx.matched) {
            result = CHOMSKY3_SUCCESS;
            if (match) {
                chomsky3_match_t *m = calloc(1, sizeof(chomsky3_match_t));
                if (!m) {
                    result = CHOMSKY3_ERROR_OUT_OF_MEMORY;
                    break;
                }

                m->start = ctx.input_start;
                m->end = ctx.input_pos;
                m->length = (size_t)(ctx.input_pos - ctx.input_start);
                m->num_groups = ctx.bytecode->header.num_captures;

                if (m->num_groups > 0) {
                    m->groups = calloc(m->num_groups, sizeof(*m->groups));
                    if (!m->groups) {
                        free(m);
                        result = CHOMSKY3_ERROR_OUT_OF_MEMORY;
                        break;
                    }

                    for (size_t i = 0; i < m->num_groups; i++) {
                        const vm_capture_t *capture = &ctx.captures[i];
                        if (capture->start && capture->end && capture->end >= capture->start) {
                            m->groups[i].start = capture->start;
                            m->groups[i].end = capture->end;
                            m->groups[i].length = (size_t)(capture->end - capture->start);
                        }
                    }
                }

                *match = m;
            }

            break;
        }

        ctx.step_count++;
    }

    if (!vm_check_limits(&ctx)) {
        result = CHOMSKY3_ERROR_RESOURCE_LIMIT;
    }

    vm_cleanup_context(&ctx);
    return result;
}

static bool vm_exec_instruction(vm_exec_context_t *ctx)
{
    const chomsky3_instruction_t *inst = &ctx->bytecode->instructions[ctx->pc];
    const char *input = ctx->input_pos;
    const char *input_end = ctx->input_end;

    switch (inst->opcode) {
        case CHOMSKY3_OP_CHAR:
            if (input >= input_end || *input != (char)inst->operand1) {
                return false;
            }
            ctx->input_pos++;
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_CHAR_RANGE:
            if (input >= input_end || *input < (char)inst->operand1 || *input > (char)inst->operand2) {
                return false;
            }
            ctx->input_pos++;
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANY_CHAR:
            if (input >= input_end) {
                return false;
            }
            if (inst->operand1 && *input == '\n') {
                return false;
            }
            ctx->input_pos++;
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_CHAR_CLASS: {
            if (input >= input_end) {
                return false;
            }
            const uint8_t *class_data = (const uint8_t *)ctx->bytecode->data + inst->operand1;
            if (!vm_match_char_class((unsigned char)*input, class_data, inst->operand2)) {
                return false;
            }
            ctx->input_pos++;
            ctx->pc++;
            return true;
        }

        case CHOMSKY3_OP_ANY_NL:
            if (input >= input_end) {
                return false;
            }
            ctx->input_pos++;
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANCHOR_NWORD: {
            bool before_word = (ctx->input_pos > ctx->input_start) &&
                               vm_is_word_char(ctx->input_pos[-1]);
            bool after_word = (ctx->input_pos < ctx->input_end) &&
                              vm_is_word_char(*ctx->input_pos);
            if (before_word != after_word) {
                return false;
            }
            ctx->pc++;
            return true;
        }

        case CHOMSKY3_OP_STRING: {
            const char *str = (const char *)ctx->bytecode->data + inst->operand1;
            uint32_t len = inst->operand2;
            if (input + len > input_end || memcmp(input, str, len) != 0) {
                return false;
            }

            ctx->input_pos += len;
            ctx->pc++;
            return true;
        }

        case CHOMSKY3_OP_STRING_ICASE: {
            const char *str = (const char *)ctx->bytecode->data + inst->operand1;
            uint32_t len = inst->operand2;
            if (input + len > input_end) {
                return false;
            }
            for (uint32_t i = 0; i < len; i++) {
                char c1 = input[i];
                char c2 = str[i];
                if (c1 >= 'A' && c1 <= 'Z') {
                    c1 += 32;
                }
                if (c2 >= 'A' && c2 <= 'Z') {
                    c2 += 32;
                }
                if (c1 != c2) {
                    return false;
                }
            }
            ctx->input_pos += len;
            ctx->pc++;
            return true;
        }

        case CHOMSKY3_OP_JUMP:
            ctx->pc = inst->operand1;
            return true;

        case CHOMSKY3_OP_SPLIT:
            if (!vm_push_frame(ctx, inst->operand2, ctx->input_pos)) {
                return false;
            }
            ctx->pc = inst->operand1;
            return true;

        case CHOMSKY3_OP_MATCH:
            ctx->matched = true;
            return true;

        case CHOMSKY3_OP_FAIL:
            return false;

        case CHOMSKY3_OP_ANCHOR_START:
            if (ctx->input_pos != ctx->input_start) {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANCHOR_END:
            if (ctx->input_pos != ctx->input_end) {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANCHOR_LINE_START:
            if (ctx->input_pos != ctx->input_start && ctx->input_pos[-1] != '\n') {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANCHOR_LINE_END:
            if (ctx->input_pos != ctx->input_end && *ctx->input_pos != '\n') {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_ANCHOR_WORD_BOUNDARY: {
            bool before_word = (ctx->input_pos > ctx->input_start) &&
                               vm_is_word_char(ctx->input_pos[-1]);
            bool after_word = (ctx->input_pos < ctx->input_end) &&
                              vm_is_word_char(*ctx->input_pos);
            if (before_word == after_word) {
                return false;
            }
            ctx->pc++;
            return true;
        }

        case CHOMSKY3_OP_SAVE_START:
        case CHOMSKY3_OP_SAVE_END:
            if (!vm_save_capture(ctx, inst->operand1, ctx->input_pos,
                                 inst->opcode == CHOMSKY3_OP_SAVE_START,
                                 ctx->stack_size != 0)) {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_BACKREF:
            if (!vm_match_backref(ctx, inst->operand1, &ctx->input_pos)) {
                return false;
            }
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_LOOK_AHEAD:
        case CHOMSKY3_OP_LOOK_AHEAD_NEG: {
            bool matched = vm_run_lookahead(ctx, inst, ctx->input_pos);
            if (ctx->stack_size == 0) {
                ctx->capture_undo_size = 0;
            }
            if (matched) {
                ctx->pc = inst->operand2;
            }
            return matched;
        }

        case CHOMSKY3_OP_REPEAT:
        case CHOMSKY3_OP_REPEAT_LAZY:
        case CHOMSKY3_OP_REPEAT_NG:
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_NOP:
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_DEBUG:
            ctx->pc++;
            return true;

        case CHOMSKY3_OP_CHECKPOINT:
            ctx->pc++;
            return true;

        default:
            return false;
    }
}

static bool vm_push_frame(vm_exec_context_t *ctx, uint32_t pc, const char *pos)
{
    if (ctx->stack_size >= ctx->stack_capacity) {
        return false;
    }

    vm_stack_frame_t *frame = &ctx->stack[ctx->stack_size++];
    frame->pc = pc;
    frame->input_pos = pos;
    frame->capture_checkpoint = ctx->capture_undo_size;
    return true;
}

static bool vm_pop_frame(vm_exec_context_t *ctx)
{
    if (ctx->stack_size == 0) {
        return false;
    }

    vm_stack_frame_t *frame = &ctx->stack[--ctx->stack_size];
    vm_restore_captures(ctx, frame->capture_checkpoint);
    ctx->pc = frame->pc;
    ctx->input_pos = frame->input_pos;
    return true;
}

static bool vm_check_limits(const vm_exec_context_t *ctx)
{
    const chomsky3_vm_limits_t *limits = &ctx->limits;

    if (limits->max_steps > 0 && ctx->step_count >= limits->max_steps) {
        return false;
    }

    if (limits->max_backtrack > 0 && ctx->backtrack_count >= limits->max_backtrack) {
        return false;
    }

    if (limits->max_stack_depth > 0 && ctx->stack_size >= limits->max_stack_depth) {
        return false;
    }

    return true;
}

static bool vm_run_lookahead(vm_exec_context_t *outer,
                             const chomsky3_instruction_t *assertion,
                             const char *pos)
{
    enum { LA_STACK_CAP = 256, LA_STEP_CAP = 100000 };

    const chomsky3_bytecode_t *bc = outer->bytecode;
    const char *input_start = outer->input_start;
    const char *input_end = outer->input_end;

    vm_stack_frame_t *stack = malloc(LA_STACK_CAP * sizeof(*stack));
    if (!stack) {
        outer->error = CHOMSKY3_ERROR_OUT_OF_MEMORY;
        return false;
    }

    size_t capture_checkpoint = outer->capture_undo_size;
    bool positive = assertion->opcode == CHOMSKY3_OP_LOOK_AHEAD;
    uint32_t pc = assertion->operand1;
    uint32_t cont_pc = assertion->operand2;
    const char *sp = pos;
    size_t stack_size = 0;
    uint64_t steps = 0;
    bool matched = false;

    while (pc < cont_pc && pc < bc->header.num_instructions) {
        if (++steps > LA_STEP_CAP) {
            break; /* pathological lookahead: treat as no-match */
        }

        const chomsky3_instruction_t *inst = &bc->instructions[pc];
        bool fail = false;

        switch (inst->opcode) {
            case CHOMSKY3_OP_CHAR:
                if (sp >= input_end || *sp != (char)inst->operand1) fail = true;
                else { sp++; pc++; }
                break;

            case CHOMSKY3_OP_CHAR_RANGE:
                if (sp >= input_end || *sp < (char)inst->operand1 || *sp > (char)inst->operand2)
                    fail = true;
                else { sp++; pc++; }
                break;

            case CHOMSKY3_OP_ANY:
                if (sp >= input_end || (inst->operand1 && *sp == '\n')) fail = true;
                else { sp++; pc++; }
                break;

            case CHOMSKY3_OP_ANY_NL:
                if (sp >= input_end) fail = true;
                else { sp++; pc++; }
                break;

            case CHOMSKY3_OP_CHAR_CLASS: {
                if (sp >= input_end) { fail = true; break; }
                const uint8_t *class_data = (const uint8_t *)bc->data + inst->operand1;
                if (!vm_match_char_class((unsigned char)*sp, class_data, inst->operand2))
                    fail = true;
                else { sp++; pc++; }
                break;
            }

            case CHOMSKY3_OP_STRING: {
                const char *str = (const char *)bc->data + inst->operand1;
                uint32_t len = inst->operand2;
                if (sp + len > input_end || memcmp(sp, str, len) != 0) fail = true;
                else { sp += len; pc++; }
                break;
            }

            case CHOMSKY3_OP_STRING_ICASE: {
                const char *str = (const char *)bc->data + inst->operand1;
                uint32_t len = inst->operand2;
                if (sp + len > input_end) { fail = true; break; }
                for (uint32_t i = 0; i < len; i++) {
                    char c1 = sp[i], c2 = str[i];
                    if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
                    if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
                    if (c1 != c2) { fail = true; break; }
                }
                if (!fail) { sp += len; pc++; }
                break;
            }

            case CHOMSKY3_OP_JUMP:
                pc = inst->operand1;
                break;

            case CHOMSKY3_OP_SPLIT:
                if (stack_size < LA_STACK_CAP) {
                    stack[stack_size++] =
                        (vm_stack_frame_t){inst->operand2, sp, outer->capture_undo_size};
                }
                /* On stack exhaustion the alternative is simply not
                 * recorded; matching continues with the first branch. */
                pc = inst->operand1;
                break;

            case CHOMSKY3_OP_MATCH:
                matched = true;
                pc = cont_pc; /* terminate loop */
                break;

            case CHOMSKY3_OP_ANCHOR_START:
                if (sp != input_start) fail = true; else pc++;
                break;

            case CHOMSKY3_OP_ANCHOR_END:
                if (sp != input_end) fail = true; else pc++;
                break;

            case CHOMSKY3_OP_ANCHOR_LINE_START:
                if (sp != input_start && sp[-1] != '\n') fail = true; else pc++;
                break;

            case CHOMSKY3_OP_ANCHOR_LINE_END:
                if (sp != input_end && *sp != '\n') fail = true; else pc++;
                break;

            case CHOMSKY3_OP_ANCHOR_WORD: {
                bool bw = (sp > input_start) && vm_is_word_char(sp[-1]);
                bool aw = (sp < input_end) && vm_is_word_char(*sp);
                if (bw == aw) fail = true; else pc++;
                break;
            }

            case CHOMSKY3_OP_ANCHOR_NWORD: {
                bool bw = (sp > input_start) && vm_is_word_char(sp[-1]);
                bool aw = (sp < input_end) && vm_is_word_char(*sp);
                if (bw != aw) fail = true; else pc++;
                break;
            }

            case CHOMSKY3_OP_SAVE_START:
            case CHOMSKY3_OP_SAVE_END:
                fail = !vm_save_capture(outer, inst->operand1, sp,
                                        inst->opcode == CHOMSKY3_OP_SAVE_START, true);
                pc++;
                break;

            case CHOMSKY3_OP_BACKREF:
                fail = !vm_match_backref(outer, inst->operand1, &sp);
                pc++;
                break;

            case CHOMSKY3_OP_LOOK_AHEAD:
            case CHOMSKY3_OP_LOOK_AHEAD_NEG:
                fail = !vm_run_lookahead(outer, inst, sp);
                pc = inst->operand2;
                break;

            case CHOMSKY3_OP_NOP:
            case CHOMSKY3_OP_DEBUG:
            case CHOMSKY3_OP_CHECKPOINT:
                pc++;
                break;

            default:
                fail = true;
                break;
        }

        if (outer->error != CHOMSKY3_OK) {
            break;
        }
        if (fail) {
            if (stack_size == 0) {
                break;
            }
            const vm_stack_frame_t *frame = &stack[--stack_size];
            vm_restore_captures(outer, frame->capture_checkpoint);
            pc = frame->pc;
            sp = frame->input_pos;
        }
    }

    free(stack);
    if (!matched || !positive) {
        vm_restore_captures(outer, capture_checkpoint);
    }
    return outer->error == CHOMSKY3_OK && matched == positive;
}

chomsky3_vm_t *chomsky3_vm_new(chomsky3_context_t *ctx,
                               const chomsky3_bytecode_t *bytecode)
{
    (void)ctx;
    chomsky3_vm_t *vm = malloc(sizeof(chomsky3_vm_t));
    if (!vm) {
        return NULL;
    }

    vm->bytecode = bytecode;
    vm->mode = CHOMSKY3_VM_MODE_MATCH;
    vm->limits = (chomsky3_vm_limits_t){0, 0, 0, 0};
    
    vm->internal = calloc(1, sizeof(vm_runtime_state_t));
    if (!vm->internal) {
        free(vm);
        return NULL;
    }
    
    return vm;
}

void chomsky3_vm_free(chomsky3_vm_t *vm)
{
    if (vm) {
        free(vm->internal);
    }
    free(vm);
}

void chomsky3_vm_set_mode(chomsky3_vm_t *vm, chomsky3_vm_mode_t mode)
{
    if (!vm) {
        return;
    }
    vm->mode = mode;
}

void chomsky3_vm_set_limits(chomsky3_vm_t *vm, const chomsky3_vm_limits_t *limits)
{
    if (!vm) {
        return;
    }
    if (!limits) {
        vm->limits = (chomsky3_vm_limits_t){0, 0, 0, 0};
        return;
    }
    vm->limits = *limits;
}

void chomsky3_vm_limits_default(chomsky3_vm_limits_t *limits)
{
    if (!limits) {
        return;
    }
    *limits = (chomsky3_vm_limits_t){0, 0, 0, 0};
}

chomsky3_error_t chomsky3_vm_execute(chomsky3_vm_t *vm,
                                     const char *input,
                                     size_t length,
                                     chomsky3_match_t **match)
{
    if (!vm || !input) {
        return CHOMSKY3_ERROR_INVALID_ARGUMENT;
    }

    if (!vm->bytecode || !vm->bytecode->header.magic || !vm->bytecode->instructions) {
        return CHOMSKY3_ERROR_INVALID_BYTECODE;
    }

    if (vm->bytecode->header.magic != CHOMSKY3_BYTECODE_MAGIC) {
        return CHOMSKY3_ERROR_INVALID_BYTECODE;
    }

    return vm_execute_internal(vm->bytecode, input, length, &vm->limits, vm->mode, match);
}

chomsky3_error_t chomsky3_vm_execute_stateful(chomsky3_vm_t *vm,
                                              const char *input,
                                              size_t length,
                                              chomsky3_vm_state_t *state,
                                              chomsky3_match_t **match)
{
    chomsky3_error_t rc = chomsky3_vm_execute(vm, input, length, match);
    if (state) {
        memset(state, 0, sizeof(*state));
        state->pc = 0;
        state->sp = 0;
        memset(&state->stats, 0, sizeof(state->stats));
    }
    return rc;
}

void chomsky3_vm_reset(chomsky3_vm_t *vm)
{
    if (!vm) {
        return;
    }
    if (vm->internal) {
        memset(vm->internal, 0, sizeof(vm_runtime_state_t));
    }
}

void chomsky3_vm_get_stats(const chomsky3_vm_t *vm, chomsky3_vm_stats_t *stats)
{
    if (!vm || !stats) {
        return;
    }

    if (vm->internal) {
        vm_runtime_state_t *state = (vm_runtime_state_t *)vm->internal;
        *stats = state->stats;
    } else {
        memset(stats, 0, sizeof(*stats));
    }
}

chomsky3_vm_state_t *chomsky3_vm_state_new(void)
{
    return calloc(1, sizeof(chomsky3_vm_state_t));
}

void chomsky3_vm_state_free(chomsky3_vm_state_t *state)
{
    free(state);
}

chomsky3_vm_state_t *chomsky3_vm_state_clone(const chomsky3_vm_state_t *state)
{
    if (!state) {
        return NULL;
    }

    chomsky3_vm_state_t *copy = calloc(1, sizeof(chomsky3_vm_state_t));
    if (!copy) {
        return NULL;
    }

    *copy = *state;
    return copy;
}
