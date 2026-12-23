#ifndef SOM_IR_VM_H
#define SOM_IR_VM_H
#include "som.h"
#include "som_ir.h"
/* Execute a message-oriented function against objects in vm. */
som_value som_ir_run(som_vm *vm,const som_ir_module *module,size_t function,
                     som_value self,size_t argc,const som_value *argv,size_t budget);
#endif
