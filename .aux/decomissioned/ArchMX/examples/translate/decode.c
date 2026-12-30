/* Decode and verify the translated ANF Program.i with generated IR.c. */
#include "IR.h"

int main(void)
{
    struct archml_ir_program program;
    char diagnostic[256];
    int printed;

    if (archml_ir_load_embedded(&program, diagnostic, sizeof diagnostic) != ARCHML_IR_OK) {
        fprintf(stderr, "%s\n", diagnostic);
        return 1;
    }
    printed = archml_ir_print(stdout, &program);
    archml_ir_program_dispose(&program);
    return printed ? 0 : 1;
}
