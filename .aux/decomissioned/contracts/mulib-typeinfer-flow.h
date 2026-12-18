/**
 * @file mulib-typeinfer-flow.h
 * @brief Bounded forward type-tag analysis of a control-flow graph.
 *
 * Define MULIB_IMPL_TYPEINFER_FLOW in one translation unit for the implementation.
 */
#ifndef MULIB_TYPEINFER_FLOW_H
#define MULIB_TYPEINFER_FLOW_H

#include <stddef.h>
#include "mulib-typeinfer-core.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MULIB_TYPEINFER_FLOW_MAX_BLOCKS 128
#define MULIB_TYPEINFER_FLOW_MAX_SLOTS 64
#define MULIB_TYPEINFER_FLOW_MAX_INSTRUCTIONS 4096

/** Bit set of possible outer runtime tags; zero is reserved for unreachable output. */
typedef unsigned char mulib_typeinfer_flow_tags_t;
enum {
    MULIB_TYPEINFER_FLOW_UNIT = 1u << 0,
    MULIB_TYPEINFER_FLOW_BOOL = 1u << 1,
    MULIB_TYPEINFER_FLOW_INT = 1u << 2,
    MULIB_TYPEINFER_FLOW_FUNCTION = 1u << 3,
    MULIB_TYPEINFER_FLOW_PRODUCT = 1u << 4,
    MULIB_TYPEINFER_FLOW_ALL = MULIB_TYPEINFER_FLOW_UNIT | MULIB_TYPEINFER_FLOW_BOOL |
                             MULIB_TYPEINFER_FLOW_INT | MULIB_TYPEINFER_FLOW_FUNCTION |
                             MULIB_TYPEINFER_FLOW_PRODUCT
};

typedef enum {
    MULIB_TYPEINFER_FLOW_SET,  /**< Replace dst with the nonempty tags mask. */
    MULIB_TYPEINFER_FLOW_COPY  /**< Replace dst with the current mask in src. */
} mulib_typeinfer_flow_opcode_t;

typedef struct {
    mulib_typeinfer_flow_opcode_t opcode;
    size_t dst;
    size_t src;                       /**< Used by COPY only. */
    mulib_typeinfer_flow_tags_t tags;  /**< Used by SET only. */
} mulib_typeinfer_flow_instruction_t;

typedef enum {
    MULIB_TYPEINFER_FLOW_STOP, /**< No successors. */
    MULIB_TYPEINFER_FLOW_JUMP, /**< Unconditional successor in target. */
    MULIB_TYPEINFER_FLOW_TEST  /**< Test slot for tag, with true and false successors. */
} mulib_typeinfer_flow_terminator_kind_t;

typedef struct {
    mulib_typeinfer_flow_terminator_kind_t kind;
    size_t target;                    /**< JUMP successor or TEST true successor. */
    size_t false_target;              /**< TEST false successor; may equal target. */
    size_t slot;                      /**< TEST slot index. */
    mulib_typeinfer_flow_tags_t tag;   /**< Exactly one tag bit for TEST. */
} mulib_typeinfer_flow_terminator_t;

typedef struct {
    const mulib_typeinfer_flow_instruction_t *instructions;
    size_t instruction_count;
    mulib_typeinfer_flow_terminator_t terminator;
} mulib_typeinfer_flow_block_t;

typedef struct {
    const mulib_typeinfer_flow_block_t *blocks;
    size_t block_count;
    size_t slot_count;
    size_t entry;
} mulib_typeinfer_flow_graph_t;

/**
 * Compute the least forward fixed point from the specified entry state.
 *
 * Pass entry_tags=NULL and entry_count=0 to start each slot at
 * MULIB_TYPEINFER_FLOW_ALL, or provide exactly graph->slot_count nonzero
 * supported masks.
 * The two output matrices have block-major layout at [block * slot_count + slot];
 * state_capacity is the capacity in masks of each matrix. block_out holds
 * the state after the instructions and before the terminator. Both matrix
 * pointers may be NULL if slot_count is zero. reachable needs block_count
 * bytes and receives 1 for reachable and 0 for unreachable blocks. Unreachable
 * blocks have only zero masks in both matrices. Unused capacity is unchanged.
 *
 * The caller owns all buffers. Outputs must not overlap any input or each
 * other. No heap allocation, retained pointers, or shared mutable state.
 *
 * @return MULIB_TYPEINFER_OK, MULIB_TYPEINFER_INVALID for malformed input or
 * missing required pointers, or MULIB_TYPEINFER_LIMIT for exceeded graph bounds
 * or insufficient output capacity. All outputs are unchanged on failure.
 */
mulib_typeinfer_status_t mulib_typeinfer_flow_analyze(
    const mulib_typeinfer_flow_graph_t *graph,
    const mulib_typeinfer_flow_tags_t *entry_tags, size_t entry_count,
    mulib_typeinfer_flow_tags_t *block_in, mulib_typeinfer_flow_tags_t *block_out,
    size_t state_capacity, unsigned char *reachable, size_t reachable_capacity);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_TYPEINFER_FLOW_H */

#if defined(MULIB_IMPL_TYPEINFER_FLOW) && !defined(MULIB_TYPEINFER_FLOW_IMPLEMENTED)
#define MULIB_TYPEINFER_FLOW_IMPLEMENTED

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

static int mulib_typeinfer_flow_valid_tags_(mulib_typeinfer_flow_tags_t tags)
{
    return tags != 0 && ((unsigned int)tags & ~(unsigned int)MULIB_TYPEINFER_FLOW_ALL) == 0;
}

static mulib_typeinfer_status_t mulib_typeinfer_flow_validate_blocks_(
    const mulib_typeinfer_flow_graph_t *graph)
{
    size_t remaining = MULIB_TYPEINFER_FLOW_MAX_INSTRUCTIONS;
    for (size_t i = 0; i < graph->block_count; ++i) {
        const mulib_typeinfer_flow_block_t *block = &graph->blocks[i];
        const mulib_typeinfer_flow_terminator_t *term = &block->terminator;
        if (block->instruction_count > remaining) return MULIB_TYPEINFER_LIMIT;
        remaining -= block->instruction_count;
        if (block->instruction_count && !block->instructions) return MULIB_TYPEINFER_INVALID;
        for (size_t j = 0; j < block->instruction_count; ++j) {
            const mulib_typeinfer_flow_instruction_t *inst = &block->instructions[j];
            if (inst->dst >= graph->slot_count) return MULIB_TYPEINFER_INVALID;
            switch (inst->opcode) {
            case MULIB_TYPEINFER_FLOW_SET:
                if (!mulib_typeinfer_flow_valid_tags_(inst->tags)) return MULIB_TYPEINFER_INVALID;
                break;
            case MULIB_TYPEINFER_FLOW_COPY:
                if (inst->src >= graph->slot_count) return MULIB_TYPEINFER_INVALID;
                break;
            default:
                return MULIB_TYPEINFER_INVALID;
            }
        }
        switch (term->kind) {
        case MULIB_TYPEINFER_FLOW_STOP:
            break;
        case MULIB_TYPEINFER_FLOW_JUMP:
            if (term->target >= graph->block_count) return MULIB_TYPEINFER_INVALID;
            break;
        case MULIB_TYPEINFER_FLOW_TEST:
            if (term->target >= graph->block_count || term->false_target >= graph->block_count ||
                term->slot >= graph->slot_count || !mulib_typeinfer_flow_valid_tags_(term->tag) ||
                (term->tag & (term->tag - 1)) != 0)
                return MULIB_TYPEINFER_INVALID;
            break;
        default:
            return MULIB_TYPEINFER_INVALID;
        }
    }
    return MULIB_TYPEINFER_OK;
}

typedef struct {
    mulib_typeinfer_flow_tags_t *block_in;
    unsigned char *reachable;
    size_t slot_count;
    size_t pending[MULIB_TYPEINFER_FLOW_MAX_BLOCKS];
    unsigned char queued[MULIB_TYPEINFER_FLOW_MAX_BLOCKS];
    size_t pending_count;
} mulib_typeinfer_flow_worklist_;

static void mulib_typeinfer_flow_merge_(mulib_typeinfer_flow_worklist_ *work,
                                       size_t target, const mulib_typeinfer_flow_tags_t *source)
{
    size_t offset = target * work->slot_count;
    int changed = !work->reachable[target];
    for (size_t slot = 0; slot < work->slot_count; ++slot) {
        mulib_typeinfer_flow_tags_t *cell = &work->block_in[offset + slot];
        mulib_typeinfer_flow_tags_t joined = (mulib_typeinfer_flow_tags_t)(*cell | source[slot]);
        changed |= joined != *cell;
        *cell = joined;
    }
    work->reachable[target] = 1;
    /* Each pending block has exactly one stack entry, including on self-edges. */
    if (changed && !work->queued[target]) {
        work->queued[target] = 1;
        work->pending[work->pending_count++] = target;
    }
}

mulib_typeinfer_status_t mulib_typeinfer_flow_analyze(
    const mulib_typeinfer_flow_graph_t *graph,
    const mulib_typeinfer_flow_tags_t *entry_tags, size_t entry_count,
    mulib_typeinfer_flow_tags_t *block_in, mulib_typeinfer_flow_tags_t *block_out,
    size_t state_capacity, unsigned char *reachable, size_t reachable_capacity)
{
    if (!graph) return MULIB_TYPEINFER_INVALID;
    const size_t blocks = graph->block_count;
    const size_t slots = graph->slot_count;
    if (blocks > MULIB_TYPEINFER_FLOW_MAX_BLOCKS || slots > MULIB_TYPEINFER_FLOW_MAX_SLOTS)
        return MULIB_TYPEINFER_LIMIT;
    /* The fixed dimension limits keep this product representable in size_t. */
    const size_t cells = blocks * slots;
    if (!graph->blocks || graph->entry >= blocks || !reachable ||
        (cells && (!block_in || !block_out)) || entry_count != (entry_tags ? slots : 0))
        return MULIB_TYPEINFER_INVALID;
    if (state_capacity < cells || reachable_capacity < blocks) return MULIB_TYPEINFER_LIMIT;
    for (size_t slot = 0; slot < entry_count; ++slot)
        if (!mulib_typeinfer_flow_valid_tags_(entry_tags[slot])) return MULIB_TYPEINFER_INVALID;
    mulib_typeinfer_status_t status = mulib_typeinfer_flow_validate_blocks_(graph);
    if (status != MULIB_TYPEINFER_OK) return status;

    /* All validation is finished before touching caller-owned outputs. */
    memset(reachable, 0, blocks);
    if (cells) {
        memset(block_in, 0, cells);
        memset(block_out, 0, cells);
    }
    mulib_typeinfer_flow_worklist_ work = {block_in, reachable, slots, {0}, {0}, 0};
    mulib_typeinfer_flow_tags_t initial[MULIB_TYPEINFER_FLOW_MAX_SLOTS];
    if (!entry_tags) {
        memset(initial, MULIB_TYPEINFER_FLOW_ALL, slots);
        entry_tags = initial;
    }
    mulib_typeinfer_flow_merge_(&work, graph->entry, entry_tags);

    while (work.pending_count) {
        const size_t index = work.pending[--work.pending_count];
        const mulib_typeinfer_flow_block_t *block = &graph->blocks[index];
        const mulib_typeinfer_flow_terminator_t *term = &block->terminator;
        work.queued[index] = 0;
        mulib_typeinfer_flow_tags_t *state = block_out;
        if (slots) {
            state += index * slots;
            memcpy(state, block_in + index * slots, slots);
        }
        for (size_t j = 0; j < block->instruction_count; ++j) {
            const mulib_typeinfer_flow_instruction_t *inst = &block->instructions[j];
            state[inst->dst] = inst->opcode == MULIB_TYPEINFER_FLOW_SET ? inst->tags : state[inst->src];
        }
        if (term->kind == MULIB_TYPEINFER_FLOW_JUMP) {
            mulib_typeinfer_flow_merge_(&work, term->target, state);
        } else if (term->kind == MULIB_TYPEINFER_FLOW_TEST) {
            const mulib_typeinfer_flow_tags_t original = state[term->slot];
            state[term->slot] = (mulib_typeinfer_flow_tags_t)(original & term->tag);
            if (state[term->slot]) mulib_typeinfer_flow_merge_(&work, term->target, state);
            state[term->slot] = (mulib_typeinfer_flow_tags_t)(
                original & (MULIB_TYPEINFER_FLOW_ALL ^ term->tag));
            if (state[term->slot]) mulib_typeinfer_flow_merge_(&work, term->false_target, state);
            state[term->slot] = original;
        }
    }
    return MULIB_TYPEINFER_OK;
}

#ifdef __cplusplus
}
#endif
#endif /* MULIB_IMPL_TYPEINFER_FLOW */
