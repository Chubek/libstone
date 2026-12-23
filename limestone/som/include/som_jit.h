#ifndef SOM_JIT_H
#define SOM_JIT_H
#include "som_ir.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "som.h"
typedef struct som_jit_code som_jit_code;
typedef struct { size_t compiled,hits,misses,rejected; } som_jit_stats;
int som_jit_enable(som_vm *,size_t);
som_jit_stats som_jit_statistics(const som_vm *);
som_jit_code *som_jit_compile(const som_ir_module *,size_t,char *,size_t);
int som_jit_call(const som_jit_code *,const int64_t *,size_t,int64_t *);
size_t som_jit_tiles(const som_jit_code *);
void som_jit_free(som_jit_code *);
#ifdef __cplusplus
}
#endif
#endif
