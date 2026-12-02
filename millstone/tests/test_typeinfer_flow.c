#define MULIB_IMPL_TYPEINFER_FLOW
#include "mulib-typeinfer-flow.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static void loop_fixed_point(void)
{
    const mulib_typeinfer_flow_instruction_t back_edge[] = {
        {MULIB_TYPEINFER_FLOW_SET, 0, 0, MULIB_TYPEINFER_FLOW_BOOL},
        {MULIB_TYPEINFER_FLOW_COPY, 1, 0, 0}
    };
    const mulib_typeinfer_flow_instruction_t on_exit[] = {
        {MULIB_TYPEINFER_FLOW_SET, 1, 0, MULIB_TYPEINFER_FLOW_FUNCTION}
    };
    const mulib_typeinfer_flow_block_t blocks[] = {
        {NULL, 0, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_TEST, 2, 3, 0, MULIB_TYPEINFER_FLOW_INT}},
        {back_edge, 2, {MULIB_TYPEINFER_FLOW_JUMP, 1, 0, 0, 0}},
        {on_exit, 1, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}}
    };
    const mulib_typeinfer_flow_graph_t graph = {blocks, 4, 2, 1};
    const mulib_typeinfer_flow_tags_t entry[] = {MULIB_TYPEINFER_FLOW_INT, MULIB_TYPEINFER_FLOW_UNIT};
    const mulib_typeinfer_flow_tags_t expected_in[] = {
        0, 0,
        MULIB_TYPEINFER_FLOW_INT | MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_UNIT | MULIB_TYPEINFER_FLOW_BOOL,
        MULIB_TYPEINFER_FLOW_INT, MULIB_TYPEINFER_FLOW_UNIT | MULIB_TYPEINFER_FLOW_BOOL,
        MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_UNIT | MULIB_TYPEINFER_FLOW_BOOL,
        0xff
    };
    const mulib_typeinfer_flow_tags_t expected_out[] = {
        0, 0,
        MULIB_TYPEINFER_FLOW_INT | MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_UNIT | MULIB_TYPEINFER_FLOW_BOOL,
        MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_BOOL,
        MULIB_TYPEINFER_FLOW_BOOL, MULIB_TYPEINFER_FLOW_FUNCTION,
        0xff
    };
    const unsigned char expected_reachable[] = {0, 1, 1, 1, 0xff};
    mulib_typeinfer_flow_tags_t block_in[9], block_out[9];
    unsigned char reachable[5];
    memset(block_in, 0xff, sizeof(block_in));
    memset(block_out, 0xff, sizeof(block_out));
    memset(reachable, 0xff, sizeof(reachable));
    assert(mulib_typeinfer_flow_analyze(&graph, entry, 2, block_in, block_out, 9, reachable, 5)
           == MULIB_TYPEINFER_OK);
    assert(memcmp(block_in, expected_in, sizeof(block_in)) == 0);
    assert(memcmp(block_out, expected_out, sizeof(block_out)) == 0);
    assert(memcmp(reachable, expected_reachable, sizeof(reachable)) == 0);
}

static void branch_narrowing(void)
{
    const mulib_typeinfer_flow_instruction_t set_product[] = {
        {MULIB_TYPEINFER_FLOW_SET, 0, 0, MULIB_TYPEINFER_FLOW_PRODUCT}
    };
    const mulib_typeinfer_flow_block_t blocks[] = {
        {NULL, 0, {MULIB_TYPEINFER_FLOW_TEST, 1, 1, 0, MULIB_TYPEINFER_FLOW_FUNCTION}},
        {set_product, 1, {MULIB_TYPEINFER_FLOW_TEST, 2, 3, 0, MULIB_TYPEINFER_FLOW_PRODUCT}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_TEST, 3, 4, 0, MULIB_TYPEINFER_FLOW_FUNCTION}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}}
    };
    const mulib_typeinfer_flow_graph_t graph = {blocks, 5, 1, 0};
    const mulib_typeinfer_flow_tags_t expected_in[] = {
        MULIB_TYPEINFER_FLOW_ALL, MULIB_TYPEINFER_FLOW_ALL,
        MULIB_TYPEINFER_FLOW_PRODUCT, 0, MULIB_TYPEINFER_FLOW_PRODUCT
    };
    const unsigned char expected_reachable[] = {1, 1, 1, 0, 1};
    mulib_typeinfer_flow_tags_t block_in[5], block_out[5];
    unsigned char reachable[5];
    assert(mulib_typeinfer_flow_analyze(&graph, NULL, 0, block_in, block_out, 5, reachable, 5)
           == MULIB_TYPEINFER_OK);
    assert(memcmp(block_in, expected_in, sizeof(block_in)) == 0);
    assert(block_out[1] == MULIB_TYPEINFER_FLOW_PRODUCT);
    assert(block_out[3] == 0);
    assert(memcmp(reachable, expected_reachable, sizeof(reachable)) == 0);
}

static void zero_slots(void)
{
    const mulib_typeinfer_flow_block_t blocks[] = {
        {NULL, 0, {MULIB_TYPEINFER_FLOW_JUMP, 1, 0, 0, 0}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_JUMP, 1, 0, 0, 0}},
        {NULL, 0, {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0}}
    };
    const mulib_typeinfer_flow_graph_t graph = {blocks, 3, 0, 0};
    unsigned char reachable[3];
    assert(mulib_typeinfer_flow_analyze(&graph, NULL, 0, NULL, NULL, 0, reachable, 3)
           == MULIB_TYPEINFER_OK);
    assert(reachable[0] == 1 && reachable[1] == 1 && reachable[2] == 0);
}

static void expect_failure(const mulib_typeinfer_flow_graph_t *graph,
                           const mulib_typeinfer_flow_tags_t *entry, size_t entry_count,
                           size_t state_capacity, size_t reachable_capacity,
                           mulib_typeinfer_status_t expected)
{
    const unsigned char sentinel[] = {0xde, 0xad, 0xbe, 0xef};
    mulib_typeinfer_flow_tags_t block_in[4], block_out[4];
    unsigned char reachable[4];
    memcpy(block_in, sentinel, sizeof(block_in));
    memcpy(block_out, sentinel, sizeof(block_out));
    memcpy(reachable, sentinel, sizeof(reachable));
    assert(mulib_typeinfer_flow_analyze(graph, entry, entry_count, block_in, block_out,
                                       state_capacity, reachable, reachable_capacity) == expected);
    assert(memcmp(block_in, sentinel, sizeof(block_in)) == 0);
    assert(memcmp(block_out, sentinel, sizeof(block_out)) == 0);
    assert(memcmp(reachable, sentinel, sizeof(reachable)) == 0);
}

static void malformed_graph(void)
{
    mulib_typeinfer_flow_instruction_t inst = {MULIB_TYPEINFER_FLOW_SET, 0, 0, MULIB_TYPEINFER_FLOW_INT};
    const mulib_typeinfer_flow_terminator_t stop = {MULIB_TYPEINFER_FLOW_STOP, 0, 0, 0, 0};
    mulib_typeinfer_flow_block_t blocks[] = {{NULL, 0, stop}, {&inst, 1, stop}};
    mulib_typeinfer_flow_graph_t graph = {blocks, 2, 2, 0};
    const mulib_typeinfer_flow_tags_t entry[] = {MULIB_TYPEINFER_FLOW_INT, 0};

    expect_failure(NULL, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    expect_failure(&graph, NULL, 1, 4, 2, MULIB_TYPEINFER_INVALID);
    expect_failure(&graph, entry, 1, 4, 2, MULIB_TYPEINFER_INVALID);
    expect_failure(&graph, entry, 2, 4, 2, MULIB_TYPEINFER_INVALID);
    expect_failure(&graph, NULL, 0, 3, 2, MULIB_TYPEINFER_LIMIT);
    expect_failure(&graph, NULL, 0, 4, 1, MULIB_TYPEINFER_LIMIT);
    graph.block_count = 0;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    graph.block_count = SIZE_MAX;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_LIMIT);
    graph.block_count = 2;
    graph.slot_count = SIZE_MAX;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_LIMIT);
    graph.slot_count = 2;
    graph.entry = 2;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    graph.entry = 0;

    /* Block 1 is disconnected but still requires valid instructions and terminator. */
    blocks[1].instructions = NULL;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    blocks[1].instructions = &inst;
    blocks[1].instruction_count = SIZE_MAX;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_LIMIT);
    blocks[1].instruction_count = 1;
    inst.dst = 2;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    inst.dst = 0;
    inst.tags = 0x80;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    inst.opcode = MULIB_TYPEINFER_FLOW_COPY;
    inst.src = 2;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    inst.src = 0;
    inst.opcode = (mulib_typeinfer_flow_opcode_t)42;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    inst.opcode = MULIB_TYPEINFER_FLOW_COPY;
    blocks[1].terminator.kind = (mulib_typeinfer_flow_terminator_kind_t)42;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    blocks[1].terminator = (mulib_typeinfer_flow_terminator_t){MULIB_TYPEINFER_FLOW_JUMP, 2, 0, 0, 0};
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    blocks[1].terminator = (mulib_typeinfer_flow_terminator_t){MULIB_TYPEINFER_FLOW_TEST, 0, 2, 0, MULIB_TYPEINFER_FLOW_INT};
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    blocks[1].terminator.false_target = 1;
    blocks[1].terminator.slot = 2;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
    blocks[1].terminator.slot = 0;
    blocks[1].terminator.tag = MULIB_TYPEINFER_FLOW_INT | MULIB_TYPEINFER_FLOW_BOOL;
    expect_failure(&graph, NULL, 0, 4, 2, MULIB_TYPEINFER_INVALID);
}

static void at_size_limits(void)
{
    enum {
        BLOCKS = MULIB_TYPEINFER_FLOW_MAX_BLOCKS,
        SLOTS = MULIB_TYPEINFER_FLOW_MAX_SLOTS,
        INSTS_PER_BLOCK = MULIB_TYPEINFER_FLOW_MAX_INSTRUCTIONS / BLOCKS
    };
    mulib_typeinfer_flow_instruction_t instructions[INSTS_PER_BLOCK + 1];
    mulib_typeinfer_flow_block_t blocks[BLOCKS];
    mulib_typeinfer_flow_tags_t block_in[BLOCKS * SLOTS], block_out[BLOCKS * SLOTS];
    unsigned char reachable[BLOCKS];
    const mulib_typeinfer_flow_graph_t graph = {blocks, BLOCKS, SLOTS, 0};
    for (size_t i = 0; i <= INSTS_PER_BLOCK; ++i) {
        instructions[i] = (mulib_typeinfer_flow_instruction_t){
            MULIB_TYPEINFER_FLOW_SET, SLOTS - 1, 0, MULIB_TYPEINFER_FLOW_UNIT
        };
    }
    for (size_t i = 0; i < BLOCKS; ++i) {
        const mulib_typeinfer_flow_terminator_kind_t kind =
            i + 1 < BLOCKS ? MULIB_TYPEINFER_FLOW_JUMP : MULIB_TYPEINFER_FLOW_STOP;
        blocks[i] = (mulib_typeinfer_flow_block_t){instructions, INSTS_PER_BLOCK, {kind, i + 1, 0, 0, 0}};
    }
    assert(mulib_typeinfer_flow_analyze(&graph, NULL, 0, block_in, block_out,
                                       sizeof(block_in), reachable, sizeof(reachable)) == MULIB_TYPEINFER_OK);
    assert(block_in[SLOTS - 1] == MULIB_TYPEINFER_FLOW_ALL);
    for (size_t i = 0; i < BLOCKS; ++i) {
        assert(reachable[i] == 1);
        assert(block_in[i * SLOTS] == MULIB_TYPEINFER_FLOW_ALL);
        assert(block_out[(i + 1) * SLOTS - 1] == MULIB_TYPEINFER_FLOW_UNIT);
    }
    ++blocks[0].instruction_count;
    assert(mulib_typeinfer_flow_analyze(&graph, NULL, 0, block_in, block_out,
                                       sizeof(block_in), reachable, sizeof(reachable)) == MULIB_TYPEINFER_LIMIT);
}

int main(void)
{
    loop_fixed_point();
    branch_narrowing();
    zero_slots();
    malformed_graph();
    at_size_limits();
    return 0;
}
