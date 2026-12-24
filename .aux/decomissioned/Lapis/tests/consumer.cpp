#include "lapis.h"
#include <cassert>
#include <cstring>

int main() {
    lapis_vm *vm = lapis_vm_new(nullptr);
    assert(vm);
    lapis_value result{};
    lapis_error error{};
    const char *src = "[1, 2, 3].map { |x| x * 10 }.last";
    assert(lapis_eval(vm, src, std::strlen(src), &result, &error) == LAPIS_OK);
    assert(result.type == LAPIS_INTEGER && result.as.integer == 30);
    lapis_vm_free(vm);
}
