#include <assert.h>
#include <string.h>
#include "MLVM/generator/vtable.h"

int main(void)
{
    mlvm_vtable_slot storage[4];
    mlvm_vtable_allocator a = {storage, 0, 4};
    mlvm_vtable_thunk_instruction ir[2];
    size_t index;
    assert(mlvm_vtable_allocate_slot(&a, NULL, "f", 1, &index) && index == 0);
    assert(mlvm_vtable_allocate_slot(&a, NULL, "g", 0, &index) && index == 1);
    assert(mlvm_vtable_allocate_slot(&a, "I", "g", 0, &index) && index == 0);
    assert(mlvm_vtable_allocate_slot(&a, "J", "g", 0, &index) && index == 0);
    assert(mlvm_vtable_allocate_slot(&a, "I", "g", 0, &index) && index == 0);
    assert(!mlvm_vtable_allocate_slot(&a, NULL, "f", 2, &index));
    assert(!mlvm_vtable_find_slot(&a, "J", "f", 1, &index));
    assert(mlvm_vtable_thunk_ir(MLVM_VTABLE_THIS_ADJUST, -8, "C__f", ir) == 2);
    assert(ir[0].op == MLVM_VTABLE_ADD_PTR_IMM && ir[0].offset == -8);
    assert(ir[1].op == MLVM_VTABLE_TAIL_CALL && !strcmp(ir[1].target, "C__f"));
    assert(mlvm_vtable_thunk_ir(MLVM_VTABLE_COVARIANT_RETURN, 7, "f", ir) == 1);
    assert(ir[0].op == MLVM_VTABLE_TAIL_CALL);
    {
        const char *child_bases[] = {"Base", "Missing"};
        const char *cycle_a[] = {"B"};
        const char *cycle_b[] = {"A"};
        mlvm_vtable_class classes[] = {
            {"Child", child_bases, 2, 0, 0}, {"Base", NULL, 0, 0, 0}
        };
        mlvm_vtable_class cycle[] = {
            {"A", cycle_a, 1, 0, 0}, {"B", cycle_b, 1, 0, 0}
        };
        size_t order[2], degree[2];
        assert(mlvm_vtable_topo_order(classes, 2, order, degree));
        assert(order[0] == 1 && order[1] == 0);
        assert(!mlvm_vtable_topo_order(cycle, 2, order, degree));
    }
    {
        const char *leaf_bases[] = {"Left", "Right"};
        const char *left_bases[] = {"Base", "External"};
        const char *right_bases[] = {"Base"};
        const char *base_bases[] = {"Leaf"};
        const mlvm_vtable_class classes[] = {
            {"Leaf", leaf_bases, 2, 0, 0},
            {"Left", left_bases, 2, 0, 0},
            {"Right", right_bases, 1, 0, 0},
            {"Base", base_bases, 1, 0, 0}
        };
        const char *ancestors[4];
        size_t count;
        assert(mlvm_vtable_ancestors(classes, 4, "Leaf", ancestors, 4, &count));
        assert(count == 4 && !strcmp(ancestors[0], "Left") &&
               !strcmp(ancestors[1], "Right") && !strcmp(ancestors[2], "Base") &&
               !strcmp(ancestors[3], "External"));
        assert(!mlvm_vtable_ancestors(classes, 4, "Leaf", ancestors, 3, &count));
        assert(count == 0);
        assert(mlvm_vtable_is_subtype(classes, 4, "Leaf", "External", ancestors, 4) == 1);
        assert(mlvm_vtable_is_subtype(classes, 4, "External", "External", NULL, 0) == 1);
        assert(mlvm_vtable_is_subtype(classes, 4, "External", "Leaf", NULL, 0) == 0);
    }
    {
        char buffer[64], small[2];
        mlvm_vtable_thunk records[] = {
            {buffer, sizeof buffer, NULL, 0}, {small, sizeof small, NULL, 0}
        };
        mlvm_vtable_thunk_store store = {records, 0, 2};
        const char *symbol;
        assert(mlvm_vtable_get_this_thunk(&store, "C", "f", "target", 0, &symbol));
        assert(!strcmp(symbol, "target") && store.count == 0);
        assert(mlvm_vtable_get_this_thunk(&store, "C", "f", "target", -8, &symbol));
        assert(!strcmp(symbol, "__thunk_adj_-8_C_f"));
        assert(mlvm_vtable_get_this_thunk(&store, "C", "f", "other", -8, &symbol));
        assert(store.count == 1 && !strcmp(records[0].target, "target"));
        assert(!mlvm_vtable_get_this_thunk(&store, "C", "g", "x", 1, &symbol));
        assert(store.count == 1);
    }
    {
        const char *args[] = {"x", "y"};
        mlvm_vtable_lowering lower = {&a, 4, 0};
        mlvm_vtable_call_instruction call[3];
        assert(!mlvm_vtable_lower_call(&lower, NULL, "missing", 0, NULL,
                                       "obj", NULL, args, 2, call));
        assert(lower.temp_counter == 0);
        assert(mlvm_vtable_lower_call(&lower, NULL, "g", 0, "result",
                                      "obj", NULL, args, 2, call) == 3);
        assert(call[0].op == MLVM_VTABLE_LOAD_VPTR && call[0].temp == 1);
        assert(call[1].op == MLVM_VTABLE_LOAD_SLOT && call[1].slot_index == 1 &&
               call[1].slot_size == 4 && call[1].input_temp == 1);
        assert(call[2].op == MLVM_VTABLE_INDIRECT_CALL && call[2].input_temp == 2 &&
               !strcmp(call[2].receiver, "obj") && call[2].args == args);
        assert(mlvm_vtable_lower_call(&lower, "I", "g", 0, NULL,
                                      "data", "itab", NULL, 0, call) == 2);
        assert(call[0].temp == 3 && !strcmp(call[0].pointer, "itab"));
        assert(call[1].input_temp == 3 && !strcmp(call[1].receiver, "data"));
    }
    return 0;
}
