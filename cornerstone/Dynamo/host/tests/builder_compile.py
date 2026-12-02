"""Generate and run a strict C11 consumer of the operation instance API."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


CONSUMER = """\
#include "threeaddr_generated.h"
#include <stdio.h>
#include <string.h>

typedef dynamo_generated_threeaddr_operation_instance Instance;

#define CHECK(condition) do { \\
    if (!(condition)) { \\
        fprintf(stderr, "check failed at line %d: %s\\n", __LINE__, #condition); \\
        return 1; \\
    } \\
} while (0)

int main(void)
{
    size_t count = 0;
    const dynamo_generated_threeaddr_operation *ops =
        dynamo_generated_threeaddr_operations(&count);
    size_t add = 0;
    while (add < count && strcmp(ops[add].name, "add") != 0)
        ++add;
    CHECK(add < count && ops[add].operand_count == 3);

    const int dst = 0, lhs = 1, rhs = 2;
    const void *const operands[] = { &dst, &lhs, &rhs };
    const void *const missing[] = { &dst, NULL, &rhs };
    const void *const extra[] = { &dst, &lhs, &rhs, &rhs };
    Instance op = { count, 0, NULL };
    CHECK(dynamo_generated_threeaddr_build_operation(&op, add, 3, operands) == 1);
    CHECK(op.opcode == add && op.operand_count == 3 && op.operands == operands);
    CHECK(dynamo_generated_threeaddr_verify_operation(&op) == 1);

    const Instance invalid[] = {
        { count, 3, operands }, /* Unknown opcode (one past the end). */
        { add, 2, operands },   /* Too few operands. */
        { add, 4, extra },      /* Too many operands. */
        { add, 3, NULL },       /* Missing operand array. */
        { add, 3, missing },    /* Missing individual operand. */
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        const Instance *bad = &invalid[i];
        CHECK(dynamo_generated_threeaddr_verify_operation(bad) == 0);
        CHECK(dynamo_generated_threeaddr_build_operation(
            &op, bad->opcode, bad->operand_count, bad->operands) == 0);
        CHECK(op.opcode == add && op.operand_count == 3 && op.operands == operands);
    }
    CHECK(dynamo_generated_threeaddr_verify_operation(NULL) == 0);
    CHECK(dynamo_generated_threeaddr_build_operation(NULL, add, 3, operands) == 0);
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
    with tempfile.TemporaryDirectory(prefix="dynamo-builder-") as temp:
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
