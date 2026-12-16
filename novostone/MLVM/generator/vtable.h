#ifndef MLVM_SUBSYSTEMS_VTABLE_H
#define MLVM_SUBSYSTEMS_VTABLE_H

/* The slot identity in generator/vtable.py is method name plus arity,
 * not the parameter or return types. Storage and strings are caller-owned. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    const char *name;
    size_t arity;
    /* NULL is the primary namespace; non-NULL is an interface name. */
    const char *interface_name;
    size_t index;
} mlvm_vtable_slot;

typedef struct {
    mlvm_vtable_slot *slots;
    size_t count;
    size_t capacity;
} mlvm_vtable_allocator;

static inline int
mlvm_vtable_same_namespace(const char *a, const char *b)
{
    return (!a && !b) || (a && b && strcmp(a, b) == 0);
}

static inline int
mlvm_vtable_find_slot(const mlvm_vtable_allocator *a, const char *iface,
                      const char *name, size_t arity, size_t *index)
{
    size_t i;
    for (i = 0; i < a->count; ++i) {
        const mlvm_vtable_slot *s = &a->slots[i];
        if (s->arity == arity && strcmp(s->name, name) == 0 &&
            mlvm_vtable_same_namespace(s->interface_name, iface)) {
            if (index) *index = s->index;
            return 1;
        }
    }
    return 0;
}

/* Returns 0 if caller-provided storage is full; existing slots still succeed. */
static inline int
mlvm_vtable_allocate_slot(mlvm_vtable_allocator *a, const char *iface,
                          const char *name, size_t arity, size_t *index)
{
    size_t i, next = 0;
    if (mlvm_vtable_find_slot(a, iface, name, arity, index)) return 1;
    if (a->count == a->capacity) return 0;
    for (i = 0; i < a->count; ++i)
        if (mlvm_vtable_same_namespace(a->slots[i].interface_name, iface))
            ++next;
    a->slots[a->count++] = (mlvm_vtable_slot){name, arity, iface, next};
    if (index) *index = next;
    return 1;
}

typedef enum {
    MLVM_VTABLE_THIS_ADJUST,
    MLVM_VTABLE_COVARIANT_RETURN,
    MLVM_VTABLE_INTERFACE_BRIDGE
} mlvm_vtable_thunk_kind;

typedef enum {
    MLVM_VTABLE_ADD_PTR_IMM,
    MLVM_VTABLE_TAIL_CALL
} mlvm_vtable_thunk_opcode;

typedef struct {
    mlvm_vtable_thunk_opcode op;
    long offset;
    const char *target;
} mlvm_vtable_thunk_instruction;

/* The Python implementation emits no return adjustment for covariant thunks. */
static inline size_t
mlvm_vtable_thunk_ir(mlvm_vtable_thunk_kind kind, long this_offset,
                     const char *target, mlvm_vtable_thunk_instruction out[2])
{
    size_t n = 0;
    if (kind == MLVM_VTABLE_THIS_ADJUST && this_offset != 0)
        out[n++] = (mlvm_vtable_thunk_instruction){
            MLVM_VTABLE_ADD_PTR_IMM, this_offset, NULL};
    out[n++] = (mlvm_vtable_thunk_instruction){
        MLVM_VTABLE_TAIL_CALL, 0, target};
    return n;
}

/* Hierarchy nodes and all referenced arrays/strings remain caller-owned.
 * The topological output and scratch arrays each have room for count entries.
 * Unknown bases are ignored, as in HierarchyGraph.topo_order(). */
typedef struct {
    const char *name;
    const char *const *bases;
    size_t base_count;
    int is_abstract;
    int is_interface;
} mlvm_vtable_class;

/* Store borrowed names in breadth-first order, in declared base order within
 * each class. Unknown base names are included but have no parents. A cycle
 * does not repeat names or include the starting class in its own ancestors.
 * Returns zero if capacity is insufficient; *ancestor_count is zero then. */
static inline int
mlvm_vtable_ancestors(const mlvm_vtable_class *classes, size_t count,
                      const char *name, const char **ancestors, size_t capacity,
                      size_t *ancestor_count)
{
    const char *current = name;
    size_t head = 0, tail = 0;
    *ancestor_count = 0;
    for (;;) {
        size_t node = 0;
        while (node < count && strcmp(classes[node].name, current)) ++node;
        if (node != count) {
            for (size_t edge = 0; edge < classes[node].base_count; ++edge) {
                const char *base = classes[node].bases[edge];
                size_t seen = 0;
                if (!strcmp(base, name)) continue;
                while (seen < tail && strcmp(ancestors[seen], base)) ++seen;
                if (seen != tail) continue;
                if (tail == capacity) return 0;
                ancestors[tail++] = base;
            }
        }
        if (head == tail) break;
        current = ancestors[head++];
    }
    *ancestor_count = tail;
    return 1;
}

/* Returns 1 for a match, 0 for no match, or -1 for insufficient scratch. */
static inline int
mlvm_vtable_is_subtype(const mlvm_vtable_class *classes, size_t count,
                       const char *derived, const char *base,
                       const char **scratch, size_t capacity)
{
    size_t ancestors;
    if (!strcmp(derived, base)) return 1;
    if (!mlvm_vtable_ancestors(classes, count, derived, scratch, capacity,
                               &ancestors))
        return -1;
    for (size_t i = 0; i < ancestors; ++i)
        if (!strcmp(scratch[i], base)) return 1;
    return 0;
}

static inline int
mlvm_vtable_topo_order(const mlvm_vtable_class *classes, size_t count,
                       size_t *order, size_t *degree)
{
    size_t i, j, k, head = 0, tail = 0;
    for (i = 0; i < count; ++i) {
        degree[i] = 0;
        for (j = 0; j < classes[i].base_count; ++j)
            for (k = 0; k < count; ++k)
                if (!strcmp(classes[i].bases[j], classes[k].name)) {
                    ++degree[i];
                    break;
                }
    }
    for (i = 0; i < count; ++i)
        if (!degree[i]) order[tail++] = i;
    while (head < tail) {
        size_t parent = order[head++];
        for (i = 0; i < count; ++i)
            for (j = 0; j < classes[i].base_count; ++j)
                if (!strcmp(classes[i].bases[j], classes[parent].name) &&
                    --degree[i] == 0)
                    order[tail++] = i;
    }
    return tail == count;
}

typedef struct {
    char *name;
    size_t name_capacity;
    const char *target;
    long this_offset;
} mlvm_vtable_thunk;

typedef struct {
    mlvm_vtable_thunk *items;
    size_t count;
    size_t capacity;
} mlvm_vtable_thunk_store;

/* Each unused record supplies its own writable name buffer. On failure no
 * record is added; zero offset returns the original target without allocation. */
static inline int
mlvm_vtable_get_this_thunk(mlvm_vtable_thunk_store *store,
                           const char *class_name, const char *method_name,
                           const char *target, long offset, const char **symbol)
{
    size_t i;
    int n;
    if (!offset) {
        *symbol = target;
        return 1;
    }
    /* Compare components through the exact generated name, including the
     * source's intentional collisions between equal names. */
    for (i = 0; i < store->count; ++i) {
        mlvm_vtable_thunk *t = &store->items[i];
        int prefix = snprintf(NULL, 0, "__thunk_adj_%ld_%s_%s",
                              offset, class_name, method_name);
        if (prefix >= 0 && (size_t)prefix == strlen(t->name)) {
            size_t class_len = strlen(class_name), method_len = strlen(method_name);
            char offset_buf[64];
            int len = snprintf(offset_buf, sizeof offset_buf, "__thunk_adj_%ld_", offset);
            if (len >= 0 && (size_t)len < sizeof offset_buf &&
                !strncmp(t->name, offset_buf, (size_t)len) &&
                !strncmp(t->name + len, class_name, class_len) &&
                t->name[len + class_len] == '_' &&
                !memcmp(t->name + len + class_len + 1, method_name, method_len))
                { *symbol = t->name; return 1; }
        }
    }
    if (store->count >= store->capacity) return 0;
    {
        mlvm_vtable_thunk *t = &store->items[store->count];
        n = snprintf(t->name, t->name_capacity, "__thunk_adj_%ld_%s_%s",
                     offset, class_name, method_name);
        if (n < 0 || (size_t)n >= t->name_capacity) return 0;
        t->target = target;
        t->this_offset = offset;
        ++store->count;
        *symbol = t->name;
    }
    return 1;
}

typedef enum {
    MLVM_VTABLE_LOAD_VPTR,
    MLVM_VTABLE_LOAD_SLOT,
    MLVM_VTABLE_INDIRECT_CALL
} mlvm_vtable_call_opcode;

/* Temporary identifiers are numeric; the caller can render them as the
 * source's vptr_N/fn_N/ifn_N. Call arguments are receiver followed by args. */
typedef struct {
    mlvm_vtable_call_opcode op;
    size_t temp;
    size_t input_temp;
    const char *pointer;
    size_t slot_index;
    size_t slot_size;
    const char *dest;
    const char *receiver;
    const char *const *args;
    size_t arg_count;
} mlvm_vtable_call_instruction;

typedef struct {
    const mlvm_vtable_allocator *allocator;
    size_t ptr_size;
    size_t temp_counter;
} mlvm_vtable_lowering;

/* Returns instruction count, or zero when the slot has not been allocated.
 * No counter is consumed on a missing slot. */
static inline size_t
mlvm_vtable_lower_call(mlvm_vtable_lowering *lowering, const char *iface,
                      const char *name, size_t arity, const char *dest,
                      const char *receiver, const char *itable,
                      const char *const *args, size_t arg_count,
                      mlvm_vtable_call_instruction out[3])
{
    size_t slot, n = 0, vptr = 0, fn;
    if (!mlvm_vtable_find_slot(lowering->allocator, iface, name, arity, &slot))
        return 0;
    if (!iface) {
        vptr = ++lowering->temp_counter;
        out[n++] = (mlvm_vtable_call_instruction){
            .op = MLVM_VTABLE_LOAD_VPTR, .temp = vptr, .pointer = receiver};
    }
    fn = ++lowering->temp_counter;
    out[n++] = (mlvm_vtable_call_instruction){
        .op = MLVM_VTABLE_LOAD_SLOT, .temp = fn, .input_temp = vptr,
        .pointer = iface ? itable : NULL, .slot_index = slot,
        .slot_size = lowering->ptr_size};
    out[n++] = (mlvm_vtable_call_instruction){
        .op = MLVM_VTABLE_INDIRECT_CALL, .input_temp = fn, .dest = dest,
        .receiver = receiver, .args = args, .arg_count = arg_count};
    return n;
}

#endif
