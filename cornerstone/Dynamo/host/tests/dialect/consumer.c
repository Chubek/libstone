#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail_allocation;
static void *test_calloc(size_t count, size_t size) {
    return fail_allocation ? NULL : calloc(count, size);
}
#define calloc test_calloc
#include "skein-generated.h"
#undef calloc
#include "skein-aliases.h"

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "consumer failed line %d\n", __LINE__); return 1; } \
} while (0)

static int visit_braid(void *ctx, size_t index, const op_desc *decl, const inst *op) {
    size_t *visited = ctx;
    if (index != *visited || decl->opcode != op->opcode || op->operand_count != 2)
        return -10;
    ++*visited;
    return 0;
}

int main(void) {
    program *p = program_create();
    CHECK(p);
    word a = word_input(p), b = word_input(p), result;
    boolean flag = boolean_input(p);
    word wrong = {flag.handle};
    CHECK(build_braid(p, a, wrong, &result) == -6);
    CHECK(p->op_count == 0 && p->value_count == 3);
    CHECK(build_braid(p, a, b, &result) == 0 && verify_types(p));

    size_t visited = 0;
    CHECK(visit(p, visit_braid, &visited) == 0 && visited == 1);
    uint64_t bits = 0, inputs[] = {270, 20, 1};
    CHECK(execute(p, inputs, 3, result.handle, &bits) == 0 && bits == 24);
    CHECK(execute(p, inputs, 2, result.handle, &bits) == -1 && bits == 24);

    const size_t n = serialize(p, NULL, 0);
    uint64_t data[16] = {0}, roundtrip[16] = {0};
    CHECK(n == 10 && serialize(p, data, n - 1) == n && data[0] == 0);
    CHECK(serialize(p, data, n) == n);
    program *copy = deserialize(data, n);
    CHECK(copy && serialize(copy, roundtrip, n) == n &&
          memcmp(data, roundtrip, n * sizeof(*data)) == 0);
    program_destroy(copy);
    CHECK(!deserialize(data, n - 1) && !deserialize(data, n + 1));
    data[1] ^= 1;
    CHECK(!deserialize(data, n));
    data[1] ^= 1;
    data[n - 1] = flag.handle;
    CHECK(!deserialize(data, n));
    data[n - 1] = b.handle;
    fail_allocation = 1;
    CHECK(!program_create() && !deserialize(data, n));
    fail_allocation = 0;

    p->ops[0].operands[1] = flag.handle;
    CHECK(verify(p) && !verify_types(p));
    p->op_count = (size_t)-1;
    CHECK(!verify(p));
    program_destroy(p);

    p = program_create();
    CHECK(p);
    a = word_input(p);
    boolean negative;
    CHECK(build_strand(p, a, &negative) == 0 && verify_types(p));
    for (uint64_t x = 0; x < 256; ++x)
        CHECK(execute(p, &x, 1, negative.handle, &bits) == 0 && bits == (x >= 128));
    program_destroy(p);
    puts("PASS C11 typed build/execute/visit/round-trip/refusals and 256 signed comparisons");
    return 0;
}
