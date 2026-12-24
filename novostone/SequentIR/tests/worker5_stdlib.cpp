#include "sequentir/embed.h"
#include <cassert>
#include <cstdint>
#include <memory>
#include <string>

static int collect(void *user, const char *data, size_t size) {
    static_cast<std::string *>(user)->append(data, size);
    return 0;
}

static int reject_output(void *, const char *, size_t) { return 1; }

int main() {
    std::unique_ptr<seq_context, decltype(&seq_destroy)> c(seq_create(), seq_destroy);
    assert(c);
    std::string output;
    auto invoke = [&](const char *name, const char *input) {
        output.clear();
        return seq_invoke(c.get(), name, input, collect, &output);
    };
    assert(!invoke("std.math.sum", "") && output == "0");
    assert(!invoke("std.math.sum", " \t\r\n\v\f") && output == "0");
    assert(!invoke("std.math.sum", "4294967295\r\n2\v3\f4\t5 ") && output == "13");
    for (const char *invalid : {"4294967296", "-1", "+1", "1x", "1 2,3", "0x10"}) {
        assert(invoke("std.math.sum", invalid));
        assert(output.empty());
    }
    assert(!invoke("std.bits.popcount", "4294967295") && output == "32");
    assert(invoke("std.bits.popcount", "4294967296") && output.empty());
    assert(!invoke("std.text.length", "abc") && output == "3");
    assert(seq_invoke(c.get(), "std.math.sum", "1", reject_output, nullptr));
    assert(seq_invoke(c.get(), "std.text.length", "abc", reject_output, nullptr));
}
