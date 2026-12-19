#include "mull.h"
#include <stdio.h>

static mull_value scale(mull_vm *vm, size_t count, const mull_value *args, void *data) {
    double n;
    if (count != 1) return mull_fail(vm, "Scale expects one argument");
    if (!mull_as_number(vm, args[0], &n)) return 0;
    return mull_number(vm, n * *(const double *)data);
}

int main(void) {
    mull_vm *vm = mull_new();
    if (!vm) return 1;
    double factor = 3, answer;
    mull_value key = mull_string(vm, "Scale", 5);
    mull_value fn = mull_function(vm, scale, &factor);
    mull_value module = mull_record(vm, 1, &key, &fn);
    if (!module || !mull_define(vm, "C", module)) goto fail;

    /* C calls a MuLL closure, which calls back into C. */
    const char source[] = "return fn(x) { return C:Scale(x) + 6; };";
    mull_value closure = mull_eval(vm, source, sizeof source - 1, "example.mull");
    if (!closure) goto fail;
    mull_value input = mull_number(vm, 12);
    mull_value result = mull_call(vm, closure, 1, &input);
    if (!result || !mull_as_number(vm, result, &answer)) goto fail;
    printf("%.0f\n", answer);
    mull_free(vm);
    return answer == 42 ? 0 : 1;
fail:
    fprintf(stderr, "%s\n", mull_error(vm));
    mull_free(vm);
    return 1;
}
