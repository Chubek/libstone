#ifndef CEPHYR_RUNTIME_H
#define CEPHYR_RUNTIME_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#pragma GCC visibility push(default)
#endif
#define CEPHYR_RUNTIME_ABI 1
#define CEPHYR_RT_CHECK 1u
#define CEPHYR_RT_NATIVE 2u
typedef struct cephyr_runtime cephyr_runtime;
typedef struct cephyr_module cephyr_module;
enum cephyr_kind { CEPHYR_VOID, CEPHYR_I64, CEPHYR_HANDLE };
typedef struct cephyr_value {
    uint32_t kind;
    int64_t value;
} cephyr_value;
typedef struct cephyr_operation {
    const char *name;
    uint32_t argc, result, args[8];
} cephyr_operation;

/* One caller at a time per runtime. Modules and descriptors are borrowed
   until close. Import and call return zero on success. */
unsigned cephyr_rt_version(void);
cephyr_runtime *cephyr_rt_open(unsigned flags);
/* Copies all options. Configure before importing any module. */
int cephyr_rt_configure(cephyr_runtime *, const char *path, const char *driver,
                        const char *cc, const char *timeout_seconds);
void cephyr_rt_close(cephyr_runtime *);
const char *cephyr_rt_error(const cephyr_runtime *);
int cephyr_rt_import(cephyr_runtime *, const char *, const cephyr_module **);
size_t cephyr_rt_count(const cephyr_module *);
const cephyr_operation *cephyr_rt_operation(const cephyr_module *, size_t index);
int cephyr_rt_call(cephyr_runtime *, const cephyr_module *, size_t index,
                   const cephyr_value *, size_t argc, cephyr_value *result);
#if defined(__GNUC__)
#pragma GCC visibility pop
#endif
#ifdef __cplusplus
}
#endif
#endif
