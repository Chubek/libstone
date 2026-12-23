// AFL fuzzer for arbitrary inputs to the public parser.
#include "chomsky3/chomsky3.h"

#include <unistd.h>

__AFL_FUZZ_INIT();

int main() {
    __AFL_INIT();
    const auto *data = reinterpret_cast<const char *>(__AFL_FUZZ_TESTCASE_BUF);
    auto *parser = chomsky3_parser_new("^([a-z]+|[0-9]+)([ \\t]+[a-z]+)*$", nullptr);
    if (!parser) return 1;

    while (__extension__ __AFL_LOOP(10000)) {
        chomsky3_parse(parser, data, __AFL_FUZZ_TESTCASE_LEN);
    }
    chomsky3_parser_free(parser);
    return 0;
}
