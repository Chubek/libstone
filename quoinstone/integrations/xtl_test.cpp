#include "xtl.hpp"
#include <cassert>

int main() {
    domtex::integrations::Xtl xtl;
    auto result = xtl.eval("set value hello");
    assert(result.status == XTL_OK && result.text == "hello");
    result = xtl.eval("set value");
    assert(result.status == XTL_OK && result.text == "hello");
    result = xtl.eval("nonexistent_command");
    assert(result.status != XTL_OK && !result.text.empty());
}
