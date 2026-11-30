// Development-only gate: proves this build really is sanitizer-instrumented.
// CTest registers it only when CCAMR_SANITIZE contains "address". Not
// installed and not part of the consumer interface.
#include <iostream>

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CCAMR_HAS_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define CCAMR_HAS_ASAN 1
#endif

int main() {
#ifdef CCAMR_HAS_ASAN
    std::cout << "address sanitizer is active\n";
    return 0;
#else
    std::cerr << "address sanitizer is NOT active: CCAMR_SANITIZE was ignored\n";
    return 1;
#endif
}
