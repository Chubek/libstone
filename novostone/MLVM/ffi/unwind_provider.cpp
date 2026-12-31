#include "unwind_provider.h"

#if !defined(__linux__) || !defined(__x86_64__) || !defined(__GXX_ABI_VERSION) || !defined(__EXCEPTIONS)
#error "The unwind provider requires Linux AMD64, the Itanium C++ ABI, and exceptions"
#endif

namespace {

struct Guard {
    mlvm_ffi_unwind_cleanup cleanup;
    void *user;
    ~Guard() noexcept { cleanup(user); }
};

} // namespace

extern "C" uint32_t mlvm_ffi_itanium_abi_v1(void)
{
    return MLVM_FFI_UNWIND_PROFILE_ABI;
}

// C++ exceptions are intentionally allowed to cross this C-linkage frame.
// The compiler emits the real CFI, personality, cleanup landing pad, LSDA,
// and _Unwind_Resume edge for Guard's noexcept destructor.
extern "C" __attribute__((noinline)) int mlvm_ffi_itanium_cleanup_v1(
    mlvm_ffi_unwind_work work, mlvm_ffi_unwind_cleanup cleanup, void *user)
{
    Guard guard{cleanup, user};
    return work(user);
}

