#ifndef MLVM_FFI_UNWIND_PROVIDER_H
#define MLVM_FFI_UNWIND_PROVIDER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed host ABI of the trusted Linux SysV AMD64 / Itanium provider. The
   caller supplies live functions and user storage, never serialized pointers.
   work may throw a C++ exception through the boundary. cleanup must not throw
   and is called once on both normal return and exception propagation. */
typedef int (*mlvm_ffi_unwind_work)(void *user);
typedef void (*mlvm_ffi_unwind_cleanup)(void *user);
typedef int (*mlvm_ffi_unwind_landing_pad)(mlvm_ffi_unwind_work work,
                                           mlvm_ffi_unwind_cleanup cleanup,
                                           void *user);

#define MLVM_FFI_UNWIND_PROFILE_ABI UINT32_C(0x4d4c0101)
#define MLVM_FFI_UNWIND_PROFILE_NAME "sysv-amd64-linux-itanium-v1"
#define MLVM_FFI_UNWIND_ENTRY_SYMBOL "mlvm_ffi_itanium_cleanup_v1"
#define MLVM_FFI_UNWIND_ABI_SYMBOL "mlvm_ffi_itanium_abi_v1"

/* These are exported by the provider DSO, not the value-only catalog. */
uint32_t mlvm_ffi_itanium_abi_v1(void);
int mlvm_ffi_itanium_cleanup_v1(mlvm_ffi_unwind_work work,
                                mlvm_ffi_unwind_cleanup cleanup, void *user);

#ifdef __cplusplus
}
#endif
#endif
