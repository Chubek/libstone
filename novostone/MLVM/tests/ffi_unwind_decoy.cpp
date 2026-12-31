#include "MLVM/ffi/unwind_provider.h"

// Normal cleanup works, but exception unwinding skips it. The capability
// layer must reject this DSO despite matching symbols, ABI tag and CFI.
extern "C" uint32_t mlvm_ffi_itanium_abi_v1(void)
{
    return MLVM_FFI_UNWIND_PROFILE_ABI;
}

extern "C" int mlvm_ffi_itanium_cleanup_v1(mlvm_ffi_unwind_work work,
                                            mlvm_ffi_unwind_cleanup cleanup, void *user)
{
    const auto value = work(user);
    cleanup(user);
    return value;
}
