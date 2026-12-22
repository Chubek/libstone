#ifndef MLVM_MEMORY_LAYOUT_H
#define MLVM_MEMORY_LAYOUT_H

/* Checked byte layouts for a caller-specified ABI. This API computes layouts;
 * it does not allocate memory or infer target ABI rules. Alignments must be
 * nonzero powers of two. Outputs are unchanged on failure. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    size_t size;
    size_t alignment;
} mlvm_memory_layout;

static inline int mlvm_memory_align_up(size_t value, size_t alignment, size_t *out)
{
    size_t mask;
    if (!out || !alignment || (alignment & (alignment - 1))) return 0;
    mask = alignment - 1;
    if (value > SIZE_MAX - mask) return 0;
    *out = (value + mask) & ~mask;
    return 1;
}

/* Arrays have an aligned element stride, including for non-padded inputs. */
static inline int mlvm_memory_layout_array(mlvm_memory_layout element, size_t count,
                                           mlvm_memory_layout *out)
{
    size_t stride;
    mlvm_memory_layout result;
    if (!out || !mlvm_memory_align_up(element.size, element.alignment, &stride) ||
        (stride && count > SIZE_MAX / stride)) return 0;
    result.size = stride * count;
    result.alignment = element.alignment;
    *out = result;
    return 1;
}

/* Field offsets are optional. If supplied, capacity must be at least count.
 * The first pass validates the entire result before modifying any output.
 * The fields, offsets and out storage must not overlap. Empty aggregates have
 * size 0 and alignment 1. */
static inline int mlvm_memory_layout_struct(const mlvm_memory_layout *fields, size_t count,
                                            size_t *offsets, size_t capacity,
                                            mlvm_memory_layout *out)
{
    size_t i, size = 0, alignment = 1, offset;
    mlvm_memory_layout result;
    if (!out || (count && !fields) || (offsets && capacity < count)) return 0;
    for (i = 0; i < count; ++i) {
        if (!mlvm_memory_align_up(size, fields[i].alignment, &offset) ||
            fields[i].size > SIZE_MAX - offset) return 0;
        size = offset + fields[i].size;
        if (fields[i].alignment > alignment) alignment = fields[i].alignment;
    }
    if (!mlvm_memory_align_up(size, alignment, &result.size)) return 0;
    result.alignment = alignment;
    if (offsets) {
        size = 0;
        for (i = 0; i < count; ++i) {
            (void)mlvm_memory_align_up(size, fields[i].alignment, &offset);
            offsets[i] = offset;
            size = offset + fields[i].size;
        }
    }
    *out = result;
    return 1;
}

static inline int mlvm_memory_layout_union(const mlvm_memory_layout *fields, size_t count,
                                           mlvm_memory_layout *out)
{
    size_t i, size = 0, alignment = 1, ignored;
    mlvm_memory_layout result;
    if (!out || (count && !fields)) return 0;
    for (i = 0; i < count; ++i) {
        if (!mlvm_memory_align_up(0, fields[i].alignment, &ignored)) return 0;
        if (fields[i].size > size) size = fields[i].size;
        if (fields[i].alignment > alignment) alignment = fields[i].alignment;
    }
    if (!mlvm_memory_align_up(size, alignment, &result.size)) return 0;
    result.alignment = alignment;
    *out = result;
    return 1;
}

#endif
