#ifndef LIMESTONE_SOM_SDK_H
#define LIMESTONE_SOM_SDK_H
#include "som.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A primitive may construct or inspect values. Return a handle from the same
 * VM, or NULL to report failure. The argument vector is borrowed for the
 * duration of the call. Do not reenter the interpreter, install bindings or
 * destroy the VM from a callback. */
typedef som_value (*som_primitive)(som_vm *, som_value, size_t,
                                   const som_value *, void *);
typedef struct {
    const char *class_name;
    int class_side;
    const char *selector;
    size_t arity;
    som_primitive invoke;
    void *context;
} som_binding;

/* Install the entire table or leave the VM's bindings unchanged. Selectors
 * use SOM syntax and must match the specified arity. Names are copied. */
int som_install(som_vm *, uint32_t abi, const som_binding *, size_t);
som_value som_fail(som_vm *, const char *);
/* Intern a NUL-terminated name in this VM; returns NULL on failure. */
som_value som_symbol(som_vm *, const char *);
som_value som_symbol_bytes(som_vm *, const char *, size_t);
const char *som_class_name(som_value);
som_value som_field(som_value, const char *);
int som_set_field(som_value, const char *, som_value);

#ifdef __cplusplus
}
#endif
#endif
