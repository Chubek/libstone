#include "ccamr.hpp"

#include <cassert>
#include <cstdint>
#include <string>

int main() {
    quotex::integrations::Ccamr lua;
    assert(lua.is_open());
    auto answer = lua.eval("return math.max(6, 7) * 6");
    assert(answer.ok());
    assert(answer.value.as_integer() && *answer.value.as_integer() == 42);
    auto text = lua.eval("return string.upper('tex')");
    assert(text.ok());
    assert(text.value.as_string() && *text.value.as_string() == "TEX");
    auto invalid = lua.eval("return )");
    assert(!invalid.ok() && !invalid.message.empty());
    auto denied = lua.eval("return os.getenv('HOME')");
    assert(!denied.ok());
    ccamr::Limits limits = lua.engine().limits();
    limits.source_bytes = 4;
    assert(lua.engine().set_limits(limits).ok());
    assert(lua.eval("return 42").status == ccamr::Status::limit_exceeded);
}
