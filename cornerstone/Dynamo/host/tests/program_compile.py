"""Generate and run a strict C11 consumer of the linear program API."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


CONSUMER = r"""
#include "threeaddr_generated.h"
#include <stdio.h>
#include <string.h>

typedef dynamo_generated_threeaddr_operation_instance Instance;
typedef dynamo_generated_threeaddr_program Program;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int rejected_unchanged(Program *program, const Instance *op,
                              Instance (*storage)[4])
{
    unsigned char before[sizeof *storage];
    memcpy(before, storage, sizeof before);
    const Program saved = *program;
    return dynamo_generated_threeaddr_append_operation(program, op) == 0 &&
           program->operations == saved.operations && program->count == saved.count &&
           program->capacity == saved.capacity && memcmp(before, storage, sizeof before) == 0;
}

int main(void)
{
    size_t op_count;
    const dynamo_generated_threeaddr_operation *ops =
        dynamo_generated_threeaddr_operations(&op_count);
    size_t add = op_count, ret = op_count;
    for (size_t i = 0; i < op_count; ++i) {
        if (strcmp(ops[i].name, "add") == 0)
            add = i;
        if (strcmp(ops[i].name, "ret") == 0)
            ret = i;
    }
    CHECK(add < op_count && ret < op_count);

    const int value = 42;
    const void *const operands[] = { &value, &value, &value };
    const void *missing[] = { &value, NULL, &value };
    Instance first, last;
    CHECK(dynamo_generated_threeaddr_build_operation(&first, ret, 1, operands) == 1);
    CHECK(dynamo_generated_threeaddr_build_operation(&last, add, 3, operands) == 1);
    const Instance sentinel = { op_count, 0, NULL };
    Instance storage[4] = { sentinel, sentinel, sentinel, sentinel };
    unsigned char initial[sizeof storage];
    memcpy(initial, storage, sizeof initial);

    Program program;
    const size_t oversized = SIZE_MAX / sizeof *storage + 1;
    CHECK(dynamo_generated_threeaddr_init_program(NULL, storage, 3) == 0);
    CHECK(dynamo_generated_threeaddr_verify_program(NULL) == 0);
    CHECK(dynamo_generated_threeaddr_append_operation(NULL, &first) == 0);
    CHECK(dynamo_generated_threeaddr_init_program(&program, NULL, 0) == 1);
    CHECK(program.operations == NULL && program.count == 0 && program.capacity == 0);
    CHECK(dynamo_generated_threeaddr_verify_program(&program) == 1);
    CHECK(rejected_unchanged(&program, &first, &storage));
    CHECK(dynamo_generated_threeaddr_init_program(&program, storage, 0) == 1);
    CHECK(dynamo_generated_threeaddr_verify_program(&program) == 1);
    CHECK(rejected_unchanged(&program, &first, &storage));
    CHECK(dynamo_generated_threeaddr_init_program(&program, storage, 3) == 1);
    CHECK(dynamo_generated_threeaddr_init_program(&program, NULL, 1) == 0);
    CHECK(dynamo_generated_threeaddr_init_program(&program, storage, oversized) == 0);
    CHECK(program.operations == storage && program.count == 0 && program.capacity == 3);
    CHECK(memcmp(initial, storage, sizeof initial) == 0);
    CHECK(dynamo_generated_threeaddr_verify_program(&program) == 1);

    /* No control-flow or operand-type assumptions: ret can precede add. */
    CHECK(dynamo_generated_threeaddr_append_operation(&program, &first) == 1);
    first = sentinel;
    CHECK(program.count == 1 && program.capacity == 3 && program.operations == storage);
    CHECK(storage[0].opcode == ret && storage[0].operand_count == 1 &&
          storage[0].operands == operands);
    CHECK(memcmp(initial + sizeof *storage, storage + 1, 3 * sizeof *storage) == 0);

    const Instance invalid[] = {
        { op_count, 3, operands }, { add, 2, operands },
        { add, 3, NULL }, { add, 3, missing },
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        CHECK(rejected_unchanged(&program, &invalid[i], &storage));
    CHECK(rejected_unchanged(&program, NULL, &storage));

    CHECK(dynamo_generated_threeaddr_append_operation(&program, &storage[0]) == 1);
    storage[2] = last;
    CHECK(dynamo_generated_threeaddr_append_operation(&program, &storage[2]) == 1);
    CHECK(program.count == 3 && storage[0].opcode == ret && storage[1].opcode == ret &&
          storage[2].opcode == add && storage[2].operands == operands);
    CHECK(dynamo_generated_threeaddr_verify_program(&program) == 1);
    CHECK(rejected_unchanged(&program, &last, &storage));
    CHECK(storage[3].opcode == sentinel.opcode);

    /* Make every physical slot valid to isolate the logical bounds checks. */
    storage[3] = last;
    Program malformed[] = {
        { storage, 4, 3 }, { NULL, 1, 2 }, { NULL, 0, 1 },
        { storage, 1, oversized },
    };
    for (size_t i = 0; i < sizeof malformed / sizeof *malformed; ++i) {
        CHECK(dynamo_generated_threeaddr_verify_program(&malformed[i]) == 0);
        CHECK(rejected_unchanged(&malformed[i], &last, &storage));
    }
    /* The malformed instance is live and not the first one; there is room. */
    storage[1] = invalid[3];
    Program external = { storage, 2, 3 };
    CHECK(dynamo_generated_threeaddr_verify_program(&external) == 0);
    CHECK(rejected_unchanged(&external, &last, &storage));
    missing[1] = &value;
    CHECK(dynamo_generated_threeaddr_verify_program(&external) == 1);

    memcpy(initial, storage, sizeof initial);
    CHECK(dynamo_generated_threeaddr_init_program(&program, storage, 3) == 1);
    CHECK(program.count == 0 && dynamo_generated_threeaddr_verify_program(&program) == 1);
    CHECK(memcmp(initial, storage, sizeof initial) == 0);
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dynamo", type=Path)
    parser.add_argument("cc")
    parser.add_argument("linear_example", type=Path)
    args = parser.parse_args()

    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    with tempfile.TemporaryDirectory(prefix="dynamo-program-") as temp:
        scratch = Path(temp)
        output = scratch / "generated"
        subprocess.run([args.dynamo.absolute(), "build", "--output-dir", output,
                        args.linear_example.absolute()], env=env, check=True)
        consumer = scratch / "consumer.c"
        consumer.write_text(CONSUMER, encoding="utf-8")
        exe = scratch / "consumer"
        subprocess.run([args.cc, "-std=c11", "-Wall", "-Wextra", "-pedantic-errors",
                        "-Werror", "-I", output, consumer, "-o", exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main()
