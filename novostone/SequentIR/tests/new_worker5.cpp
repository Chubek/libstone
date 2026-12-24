#include "sequentir/embed.h"
#include <cassert>
#include <memory>
#include <string>
#include <vector>

static int collect(void *user, const char *data, size_t size) {
    static_cast<std::string *>(user)->append(data, size);
    return 0;
}
static int reject(void *, const char *, size_t) { return 1; }

int main() {
    std::unique_ptr<seq_context, decltype(&seq_destroy)> c(seq_create(), seq_destroy);
    assert(c);
    std::string output;
    auto invoke = [&](const char *name, const std::string &input) {
        output.clear();
        return seq_invoke(c.get(), name, input.c_str(), collect, &output);
    };
    assert(!invoke("std.text.utf8_length", "") && output == "0");
    const std::string scalars = "a\xc2\x80\xe0\xa0\x80\xed\x9f\xbf"
                                "\xee\x80\x80\xf0\x90\x80\x80\xf4\x8f\xbf\xbf";
    assert(!invoke("std.text.utf8_length", scalars) && output == "7");
    assert(!invoke("std.text.length", scalars) && output == "20");
    const std::vector<std::string> invalid = {
        "\x80", "\xc0\x80", "\xc1\xbf", "\xc2", "\xc2\x20",
        "\xe0\x80\x80", "\xed\xa0\x80", "\xe1\x80", "\xe1",
        "\xf0\x80\x80\x80", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80",
        "\xf0\x90\x80", "\xf0\x90", "\xf0", "\xff"
    };
    for (const auto &s : invalid) {
        assert(invoke("std.text.utf8_length", s));
        assert(output.empty());
    }
    assert(!invoke("std.text.trim", " \t\r\n\v\fhello \tworld\r\n") &&
           output == "hello \tworld");
    assert(!invoke("std.text.trim", " \t\r\n\v\f") && output.empty());
    assert(!invoke("std.text.trim", "\xc2\xa0 x \xc2\xa0") &&
           output == "\xc2\xa0 x \xc2\xa0");
    assert(seq_invoke(c.get(), "std.text.utf8_length", "x", reject, nullptr));
    assert(seq_invoke(c.get(), "std.text.trim", " x ", reject, nullptr));
}
