#include "ArithmeticVM.h"

#include <inttypes.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    ArithmeticVM_instruction instructions[128];
    ArithmeticVM_tape tape = {instructions, 0, 128};
    ArithmeticVM_vm vm;

    if (argc != 2) {
        fputs("usage: arithmetic_vm TAPE\n", stderr);
        return 2;
    }

    const int compile_status = ArithmeticVM_compile(argv[1], &tape);
    if (compile_status != 0) {
        fprintf(stderr, "cannot assemble tape: %d\n", compile_status);
        return 1;
    }
    ArithmeticVM_init(&vm);
    const int run_status = ArithmeticVM_run(&vm, &tape, 128);
    if (run_status != 0 || !vm.vw_halted || vm.vw_sp != 1) {
        fprintf(stderr, "tape did not halt with one result: status %d, stack size %zu\n",
                run_status, vm.vw_sp);
        return 1;
    }
    printf("%" PRId64 "\n", vm.vw_stack[0]);
    return 0;
}
