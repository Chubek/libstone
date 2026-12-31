#include "MLVM/ir/compiler.h"

#include <cassert>
#include <cstring>
#include <initializer_list>
#include <memory>

using Tree = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;
static mlvm_k_value *obj() { return mlvm_k_new(MLVM_K_OBJECT); }
static mlvm_k_value *arr(std::initializer_list<mlvm_k_value *> values)
{
    auto *a = mlvm_k_new(MLVM_K_ARRAY);
    for (auto *v : values) assert(mlvm_k_push(a, v));
    return a;
}
static mlvm_k_value *str(const char *s) { return mlvm_k_string(s); }
static void put(mlvm_k_value *o, const char *k, mlvm_k_value *v) { assert(mlvm_k_put(o, k, v)); }
static const mlvm_k_value *get(const mlvm_k_value *o, const char *k)
{
    auto *v = mlvm_k_get(o, k); assert(v); return v;
}
static mlvm_k_value *instruction(const char *op, const char *result,
                                  std::initializer_list<mlvm_k_value *> args)
{
    auto *i = obj(); put(i, "op", str(op)); put(i, "result", str(result));
    put(i, "operands", arr(args)); return i;
}
static mlvm_k_value *block(const char *name, mlvm_k_value *body, mlvm_k_value *targets)
{
    auto *b = obj(); put(b, "name", str(name)); put(b, "instructions", body);
    put(b, "successors", targets); return b;
}
static Tree run(const char *kernel, const char *operation, mlvm_k_value *blocks)
{
    Tree payload(obj(), mlvm_k_free), options(obj(), mlvm_k_free);
    auto *fn = obj(); put(fn, "name", str("f")); put(fn, "entry", str("entry"));
    put(fn, "blocks", blocks);
    auto *mod = obj(); put(mod, "functions", arr({fn})); put(payload.get(), "data", mod);
    put(options.get(), "operation", str(operation));
    Tree result(mlvm_ilkern_run(kernel, payload.get(), options.get()), mlvm_k_free);
    assert(result && std::strcmp(get(get(result.get(), "result"), "status")->as.string, "ok") == 0);
    return result;
}
static const mlvm_k_value *value(const Tree &r) { return get(get(r.get(), "result"), "value"); }
static const mlvm_k_value *body(const Tree &r, size_t index)
{
    auto *functions = get(get(value(r), "module"), "functions");
    auto *blocks = get(functions->as.array.items[0], "blocks");
    return get(blocks->as.array.items[index], "instructions");
}

int main()
{
    auto *constant = instruction("const", "x", {});
    put(constant, "value", mlvm_k_integer(7));
    auto result = run("ilkern.opt.constant_sccp", "fold_constants",
        arr({block("entry", arr({instruction("add", "early", {str("x"), mlvm_k_integer(1)}),
                                  constant,
                                  instruction("add", "late", {str("x"), mlvm_k_integer(1)}),
                                  instruction("call", "x", {}),
                                  instruction("add", "after", {str("x"), mlvm_k_integer(1)})}), arr({}))}));
    auto *instructions = body(result, 0);
    assert(!std::strcmp(get(instructions->as.array.items[0], "op")->as.string, "add"));
    assert(!std::strcmp(get(instructions->as.array.items[2], "op")->as.string, "const"));
    assert(!std::strcmp(get(instructions->as.array.items[4], "op")->as.string, "add"));

    auto folded = run("langsys.optimization.constant_folding", "fold_constants",
        arr({block("entry", arr({instruction("add", "n", {mlvm_k_integer(20), mlvm_k_integer(22)})}), arr({}))}));
    assert(get(body(folded, 0)->as.array.items[0], "value")->as.integer == 42);

    auto dce = run("ilkern.opt.dead_code", "eliminate_dead_code",
        arr({block("entry", arr({instruction("add", "a", {mlvm_k_integer(1), mlvm_k_integer(2)}),
                                  instruction("add", "b", {str("a"), mlvm_k_integer(3)})}), arr({}))}));
    assert(body(dce, 0)->as.array.len == 0);
    assert(get(value(dce), "removed")->as.integer == 2);

    auto loop = run("ilkern.transform.loop_hoist", "hoist_invariants",
        arr({block("entry", arr({}), arr({str("loop")})),
             block("loop", arr({instruction("mystery_effect", "v", {})}), arr({str("loop"), str("exit")})),
             block("exit", arr({}), arr({}))}));
    assert(body(loop, 1)->as.array.len == 1);
    assert(get(get(value(loop), "report"), "hoisted_count")->as.integer == 0);
}
