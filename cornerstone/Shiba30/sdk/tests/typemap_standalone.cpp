#include <shiba30/typemap.hpp>
#include <cassert>

int main() {
    shiba30::typemap types;
    assert(types.empty() && !types.get(0));
    types.set(0, "int");
    auto snapshot = types.get(0);
    types.set(0, "const int *");
    types.set(1, "");
    assert(snapshot && *snapshot == "int");
    assert(types.size() == 2 && types.contains(0));
    assert(types.get(0) == "const int *" && types.get(1) == "");
    assert(types.erase(0) && !types.erase(0) && !types.contains(0));
    try {
        types.set(SH_NONE, "int");
        assert(false);
    } catch (const shiba30::error&) {}
    types.clear();
    assert(types.empty());
}
