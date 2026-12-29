#ifndef REPLGEN_PLUGIN_H
#define REPLGEN_PLUGIN_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define REPLGEN_PLUGIN_ABI 1u
/* All bytes are length-delimited. Calls are synchronous. Plugin may not retain
   arguments, sink, context or result pointers. No exceptions cross this ABI. */
typedef void (*replgen_write_v1)(void*,const char*,size_t);
typedef int (*replgen_directive_v1)(void* plugin, const char* args,size_t length,
                                 replgen_write_v1 write,void* context);
typedef struct {
    const char* name;
    replgen_directive_v1 run;
} replgen_binding_v1;
typedef struct {
    uint32_t abi;
    size_t size;
    const char* name;
    void* userdata;
    const replgen_binding_v1* directives;
    size_t count;
    void (*release)(void*);
} replgen_plugin_v1;
/* Returned descriptor and bindings must live until release/unload. */
typedef const replgen_plugin_v1* (*replgen_entry_v1)(void);
#ifdef __cplusplus
}
#endif
#endif
