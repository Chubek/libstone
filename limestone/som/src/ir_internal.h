#ifndef SOM_IR_INTERNAL_H
#define SOM_IR_INTERNAL_H

#include "som_ir_vm.h"

typedef struct SomIRCode {
    som_ir_module module;
    size_t peak;
} SomIRCode;

typedef struct SomIRRun {
    const som_ir_module *module;
    size_t peak;
    size_t *budget;
    const SomIRCode *owned;
} SomIRRun;

typedef struct SomIRFrame {
    struct SomIRFrame *previous;
    SomIRRun *run;
    size_t *marks;
    size_t live, bytes, marks_bytes;
    som_value slots[];
} SomIRFrame;

typedef struct SomIRInvocation {
    SomIRRun *run;
    size_t function;
} SomIRInvocation;

#if defined(__GNUC__)
#pragma GCC visibility push(hidden)
#endif

som_value som_ir_execute(som_vm *,const SomIRInvocation *,som_value,size_t,const som_value *);
som_value som_ir_frame(som_vm *,SomIRRun *,size_t,som_value,size_t,const som_value *,som_value *);
SomIRFrame *som_ir_push(som_vm *,SomIRRun *,size_t);
void som_ir_pop(som_vm *);
int som_ir_reserve_marks(som_vm *,SomIRFrame *,size_t);
void *som_ir_alloc(som_vm *,size_t);
int som_ir_owns(som_vm *,som_value);
int som_ir_returning(som_vm *);
som_value som_ir_send(som_vm *,som_value,const char *,size_t,const som_value *);
som_value som_ir_declare_class(som_vm *,const char *,const char *);
som_value som_ir_define(som_vm *,som_value,const char *,som_value,const SomIRCode *,size_t);
som_value som_ir_field(som_vm *,som_value,const char *,som_value);
som_value som_ir_hash(som_vm *,size_t,const som_value *);
int som_ir_is_hash(som_vm *,som_value);
som_value som_ir_hash_index(som_vm *,som_value,som_value,som_value);
som_value som_ir_hash_items(som_value);
size_t som_ir_hash_size(som_value);
void som_ir_array_truncate(som_value,size_t);

#if defined(__GNUC__)
#pragma GCC visibility pop
#endif

#endif
