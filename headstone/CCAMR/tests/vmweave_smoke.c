#include "CCAMRIntegerPrototype.h"
int main(void) {
    CCAMRIntegerPrototype_instruction storage[32];
    CCAMRIntegerPrototype_tape tape = {storage, 0, 32};
    CCAMRIntegerPrototype_vm vm;
    CCAMRIntegerPrototype_init(&vm);
    if (CCAMRIntegerPrototype_compile("PUSH 20 PUSH 1 ADD PUSH 2 MUL HALT", &tape)) return 1;
    if (CCAMRIntegerPrototype_run(&vm, &tape, 100)) return 2;
    return vm.vw_sp != 1 || vm.vw_stack[0] != 42;
}
