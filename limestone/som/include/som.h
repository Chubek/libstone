#ifndef LIMESTONE_SOM_H
#define LIMESTONE_SOM_H
#include <stddef.h>
#include <stdint.h>

#define SOM_ABI_VERSION 1u
typedef struct som_vm som_vm;
typedef struct som_object *som_value;
typedef enum {
    SOM_INVALID, SOM_NIL, SOM_BOOLEAN, SOM_INTEGER, SOM_DOUBLE,
    SOM_STRING, SOM_SYMBOL, SOM_ARRAY, SOM_BLOCK, SOM_CLASS, SOM_INSTANCE
} som_kind;
typedef int (*som_writer)(void *, const char *, size_t);
typedef struct {
    uint32_t version;
    size_t heap_bytes, steps, depth;
    som_writer write;
    void *context;
} som_config;

uint32_t som_abi_version(void);
som_config som_defaults(void);
som_vm *som_create(const som_config *);
void som_destroy(som_vm *);
const char *som_error(const som_vm *);
size_t som_used(const som_vm *);

/* NUL-terminated source. NULL indicates failure. SOM nil is a real handle. */
som_value som_load(som_vm *, const char *class_source);
som_value som_eval(som_vm *, const char *expressions);
som_value som_global(som_vm *, const char *);
som_value som_send(som_vm *, som_value, const char *, size_t, const som_value *);
som_kind som_type(som_value);
som_value som_nil(som_vm *);
som_value som_bool(som_vm *, int);
som_value som_int(som_vm *, int64_t);
som_value som_double(som_vm *, double);
som_value som_string(som_vm *, const char *);
int som_get_int(som_value, int64_t *);
int som_get_double(som_value, double *);
const char *som_get_string(som_value);
som_value som_array(som_vm *, size_t);
size_t som_length(som_value);
som_value som_at(som_value, size_t one_based);
int som_put(som_value, size_t one_based, som_value);
#endif
