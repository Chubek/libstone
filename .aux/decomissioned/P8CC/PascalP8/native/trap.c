#include "trap.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

_Noreturn void pascalp8_native_trap(uint64_t kind, uint64_t detail)
{
    static const char *const messages[PASCALP8_TRAP_COUNT] = {
        [PASCALP8_TRAP_DIVISION_BY_ZERO] = "division by zero",
        [PASCALP8_TRAP_DIVISION_OVERFLOW] = "signed division overflow",
        [PASCALP8_TRAP_INTEGER_OVERFLOW] = "checked integer overflow",
        [PASCALP8_TRAP_CONVERSION_OVERFLOW] = "checked conversion overflow",
        [PASCALP8_TRAP_RANGE] = "range check failed",
        [PASCALP8_TRAP_ENTRY_ABI] = "entry ABI accepts only canonical scalar values"
    };
    if (kind == PASCALP8_TRAP_EXPLICIT)
        fprintf(stderr, "pascal-p8-native: explicit trap %" PRIu64 "\n", detail);
    else
        fprintf(stderr, "pascal-p8-native: %s\n",
                kind < PASCALP8_TRAP_COUNT ? messages[kind] : "unknown trap");
    exit(EXIT_FAILURE);
}
