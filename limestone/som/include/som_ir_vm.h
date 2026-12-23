#ifndef SOM_IR_VM_H
#define SOM_IR_VM_H
#include "som.h"
#include "som_ir.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Execute a v1 function with receiver and arguments belonging to vm.
   Only nil and false are falsey. ARRAY keeps producer order. INDEX and
   SETINDEX use zero-based offsets (negative offsets count from the end).
   Missing indexes read as nil. SETINDEX writes an existing array slot and
   yields the value.
   Integer division rounds down and modulo follows the divisor's sign.
   SHL supports integers. Equality uses native SOM messages. CALL uses
   the native SOM message protocol, including one-based at:.

   HASH, CLASS, DEFINE and BLOCKCALL are outside this execution profile
   and fail when reached. An entry frame cannot have captured locals.
   Budget counts IR instructions; sends use the VM's execution limits. */
som_value som_ir_run(som_vm *vm,const som_ir_module *module,size_t function,
                     som_value self,size_t argc,const som_value *argv,size_t budget);

#ifdef __cplusplus
}
#endif
#endif
