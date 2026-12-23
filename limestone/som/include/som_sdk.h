#ifndef LIMESTONE_SOM_SDK_H
#define LIMESTONE_SOM_SDK_H
#include "som.h"

/* A primitive may construct or inspect values. Return NULL to report failure.
 * Do not reenter the interpreter or destroy the VM from a callback. */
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

int som_install(som_vm *, uint32_t abi, const som_binding *, size_t);
som_value som_fail(som_vm *, const char *);
const char *som_class_name(som_value);
som_value som_field(som_value, const char *);
int som_set_field(som_value, const char *, som_value);
#endif
