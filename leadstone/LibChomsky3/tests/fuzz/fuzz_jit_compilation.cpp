// AFL fuzzer for JIT code generation paths
#include "chomsky3/chomsky3.h"

#include <string>
#include <unistd.h>

__AFL_FUZZ_INIT();

int main() {
    __AFL_INIT();
    const auto *data = reinterpret_cast<const char *>(__AFL_FUZZ_TESTCASE_BUF);

    while (__extension__ __AFL_LOOP(10000)) {
        std::string pattern(data, __AFL_FUZZ_TESTCASE_LEN);
        auto *compiled = chomsky3_compile(nullptr, pattern.c_str(), CHOMSKY3_TARGET_JIT,
                                         CHOMSKY3_FLAG_NONE, nullptr);
        if (compiled) {
            chomsky3_pattern_free(compiled);
        }
    }
    return 0;
}
