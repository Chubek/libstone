#include <MLVM/memory/layout.h>
#include <assert.h>
#include <stdint.h>

int main(void)
{
    const mlvm_memory_layout fields[] = {{1, 1}, {4, 4}, {2, 2}};
    mlvm_memory_layout result = {99, 99};
    size_t offsets[] = {99, 99, 99};
    assert(mlvm_memory_layout_struct(fields, 3, offsets, 3, &result));
    assert(result.size == 12 && result.alignment == 4);
    assert(offsets[0] == 0 && offsets[1] == 4 && offsets[2] == 8);
    assert(mlvm_memory_layout_union(fields, 3, &result));
    assert(result.size == 4 && result.alignment == 4);
    assert(mlvm_memory_layout_array((mlvm_memory_layout){3, 4}, 2, &result));
    assert(result.size == 8 && result.alignment == 4);
    assert(mlvm_memory_layout_struct(NULL, 0, NULL, 0, &result));
    assert(result.size == 0 && result.alignment == 1);
    result = (mlvm_memory_layout){99, 99};
    assert(!mlvm_memory_layout_struct(fields, 3, offsets, 2, &result));
    assert(result.size == 99 && offsets[0] == 0);
    assert(!mlvm_memory_layout_array((mlvm_memory_layout){SIZE_MAX, 2}, 1, &result));
    assert(!mlvm_memory_layout_array((mlvm_memory_layout){8, 8}, SIZE_MAX, &result));
    assert(!mlvm_memory_layout_union((mlvm_memory_layout[]){{1, 3}}, 1, &result));
    assert(!mlvm_memory_layout_struct((mlvm_memory_layout[]){{SIZE_MAX, 1}, {1, 1}},
                                      2, offsets, 3, &result));
    assert(offsets[0] == 0 && offsets[1] == 4);
    assert(result.size == 99 && result.alignment == 99);
    return 0;
}
