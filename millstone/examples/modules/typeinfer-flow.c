/* Split an int|bool input with a tag test, then join the two paths. */
#define MULIB_IMPL_TYPEINFER_FLOW
#include "mulib-typeinfer-flow.h"
#include <stdio.h>

int main(void)
{
    const mulib_typeinfer_flow_instruction_t on_int[] = {
        {MULIB_TYPEINFER_FLOW_SET, 1, 0, MULIB_TYPEINFER_FLOW_PRODUCT}
    };
    const mulib_typeinfer_flow_instruction_t on_bool[] = {
        {MULIB_TYPEINFER_FLOW_COPY, 1, 0, 0}
    };
    const mulib_typeinfer_flow_block_t blocks[] = {
        {NULL, 0, {MULIB_TYPEINFER_FLOW_TEST, 1, 2, 0, MULIB_TYPEINFER_FLOW_INT}},
        {on_int, 1, {MULIB_TYPEINFER_FLOW_JUMP, 3, 0, 0, 0}},
        {on_bool, 1, {MULIB_TYPEINFER_FLOW_JUMP, 3, 0, 0, 0}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}}
    };
    const mulib_typeinfer_flow_graph_t graph = {blocks, 4, 2, 0};
    const mulib_typeinfer_flow_tags_t entry[] = {
        MULIB_TYPEINFER_FLOW_INT | MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_UNIT
    };
    mulib_typeinfer_flow_tags_t block_in[8], block_out[8];
    unsigned char reachable[4];
    if (mulib_typeinfer_flow_analyze(&graph, entry, 2, block_in, block_out, 8, reachable, 4)
            != MULIB_TYPEINFER_OK ||
        !reachable[1] || !reachable[2] || !reachable[3] ||
        block_in[1 * 2] != MULIB_TYPEINFER_FLOW_INT ||
        block_in[2 * 2] != MULIB_TYPEINFER_FLOW_BOOL ||
        block_out[1 * 2 + 1] != MULIB_TYPEINFER_FLOW_PRODUCT ||
        block_in[3 * 2 + 1] != (MULIB_TYPEINFER_FLOW_BOOL | MULIB_TYPEINFER_FLOW_PRODUCT))
        return 1;
    puts("slot 0: true edge int, false edge bool; slot 1 at join: bool | product");
    return 0;
}
