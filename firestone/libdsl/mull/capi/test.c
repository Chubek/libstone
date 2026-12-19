#include "mull.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <math.h>
#include <string.h>

#define EVAL(vm, s) mull_eval(vm, s, sizeof(s) - 1, "test.mull")

static mull_value apply(mull_vm *vm, size_t n, const mull_value *args, void *data) {
    if (n != 2) return mull_fail(vm, "Apply expects a function and a value");
    *(mull_value *)data = args[1];
    return mull_call(vm, args[0], 1, args + 1);
}

static mull_value echo(mull_vm *vm, size_t n, const mull_value *args, void *data) {
    (void)data;
    if (n != 1) return mull_fail(vm, "wrong arity");
    return args[0];
}

static mull_value reenter(mull_vm *vm, size_t n, const mull_value *args, void *data) {
    (void)n; (void)args; (void)data;
    return EVAL(vm, "return 9;");
}

int main(int argc, char **argv) {
    mull_vm *vm = mull_new(), *other = mull_new();
    assert(vm && other);
    size_t len;
    double number;
    int boolean;
    mull_value items[] = {mull_nil(vm), mull_bool(vm, 1), mull_number(vm, 1.5),
                          mull_string(vm, "a\0b", 3)};
    mull_value list = mull_list(vm, 4, items);
    assert(mull_size(vm, list, &len) && len == 4);
    assert(mull_type(vm, mull_at(vm, list, 0)) == MULL_NIL);
    assert(mull_as_bool(vm, items[1], &boolean) && boolean);
    assert(mull_as_number(vm, items[2], &number) && number == 1.5);
    assert(!mull_as_number(vm, items[1], &number));
    assert(!mull_as_number(vm, items[2], NULL));
    assert(!mull_at(vm, list, 4));
    assert(!mull_number(vm, INFINITY));
    assert(!mull_string(vm, NULL, 1));
    assert(!mull_list(vm, 1, NULL));
    assert(!mull_function(vm, NULL, NULL));
    assert(!mull_call(vm, list, 0, NULL));

    mull_value record = mull_record(vm, 1, &items[3], &list);
    assert(mull_size(vm, record, &len) && len == 1);
    mull_value key = mull_key(vm, record, 0);
    const char *bytes = mull_as_string(vm, key, &len);
    assert(bytes && len == 3 && memcmp(bytes, "a\0b", 3) == 0);
    assert(mull_type(vm, mull_member(vm, record, bytes, len)) == MULL_LIST);
    mull_value duplicate[] = {key, key};
    assert(!mull_record(vm, 2, duplicate, items));
    assert(mull_define(vm, "Items", list));
    assert(!mull_define(vm, "Items", record));
    assert(mull_release(vm, list));
    assert(!mull_release(vm, list));
    assert(mull_type(vm, list) == MULL_INVALID);
    assert(mull_number(other, 7));
    assert(mull_type(other, key) == MULL_INVALID);
    assert(!mull_get(other, "Items"));
    assert(mull_type(vm, mull_get(vm, "Items")) == MULL_LIST);

    mull_value expired = 0;
    assert(mull_define(vm, "Apply", mull_function(vm, apply, &expired)));
    assert(mull_define(vm, "Echo", mull_function(vm, echo, NULL)));
    assert(mull_define(vm, "Enter", mull_function(vm, reenter, NULL)));
    mull_value result = EVAL(vm, "return Apply(fn(x) { return Echo(x) + 2; }, 40);");
    assert(mull_as_number(vm, result, &number) && number == 42);
    assert(expired && mull_type(vm, expired) == MULL_INVALID);
    result = EVAL(vm, "return Echo(Items[3]);");
    bytes = mull_as_string(vm, result, &len);
    assert(bytes && len == 3 && !memcmp(bytes, "a\0b", 3));
    assert(!EVAL(vm, "return Apply();"));
    assert(strstr(mull_error(vm), "test.mull:1:") && strstr(mull_error(vm), "Apply expects"));
    assert(!EVAL(vm, "return Enter();"));
    assert(strstr(mull_error(vm), "reentrant"));
    assert(!EVAL(vm, "return 1 / 0;"));
    assert(strstr(mull_error(vm), "division by zero"));
    assert(!mull_eval_file(vm, "no-such-script.mull"));
    assert(argc == 3 && mull_add_path(vm, argv[1]));
    result = EVAL(vm, "return G:LoadLib(\"math\"):Sqrt(49);");
    assert(mull_as_number(vm, result, &number) && number == 7);
    result = mull_eval_file(vm, argv[2]);
    assert(result && mull_as_number(vm, mull_at(vm, result, 1), &number) && number == 42);
    result = EVAL(vm, "return FS:VM:Run(FS:Front:Int(42));");
    assert(result && !*mull_error(vm));
    assert(mull_as_number(vm, result, &number) && number == 42);
    assert(!mull_nil(NULL));
    mull_free(NULL);
    mull_free(other);
    mull_free(vm);
    return 0;
}
