#include <MLVM/ir/ir.h>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <memory>

namespace {

using Value = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;
using Module = std::unique_ptr<mlvm_ir_module, decltype(&mlvm_ir_free)>;

Value run(const char *operation, const mlvm_ir_module *input = nullptr,
          const mlvm_k_value *payload = nullptr, mlvm_ir_module **output = nullptr)
{
    Value reply(mlvm_ir_run(operation, input, payload, output), mlvm_k_free);
    assert(reply);
    return reply;
}

const mlvm_k_value *get(const mlvm_k_value *value, const char *key)
{
    const auto *field = mlvm_k_get(value, key);
    assert(field);
    return field;
}

bool equals(const mlvm_k_value *value, const char *expected)
{
    return value->kind == MLVM_K_STRING && std::strcmp(value->as.string, expected) == 0;
}

const mlvm_k_value *success(const Value &reply)
{
    if (!equals(get(reply.get(), "status"), "ok")) {
        const auto *diagnostics = get(reply.get(), "diagnostics");
        for (std::size_t i = 0; i < diagnostics->as.array.len; ++i)
            std::fprintf(stderr, "%s: %s\n", get(reply.get(), "operation")->as.string,
                         get(diagnostics->as.array.items[i], "message")->as.string);
    }
    assert(equals(get(reply.get(), "status"), "ok"));
    return get(reply.get(), "value");
}

const mlvm_k_value *failure(const Value &reply)
{
    assert(equals(get(reply.get(), "status"), "error"));
    const auto *diagnostics = get(reply.get(), "diagnostics");
    assert(diagnostics->kind == MLVM_K_ARRAY && diagnostics->as.array.len != 0);
    return diagnostics->as.array.items[0];
}

Module create(const char *operation, const mlvm_ir_module *input = nullptr,
              const mlvm_k_value *payload = nullptr)
{
    mlvm_ir_module *output = nullptr;
    success(run(operation, input, payload, &output));
    assert(output);
    return Module(output, mlvm_ir_free);
}

Value source(const char *text, bool check = false)
{
    Value payload(mlvm_k_new(MLVM_K_OBJECT), mlvm_k_free);
    assert(payload);
    assert(mlvm_k_put(payload.get(), "source", mlvm_k_string(text)));
    assert(mlvm_k_put(payload.get(), "source_name", mlvm_k_string("worker2.lua")));
    assert(mlvm_k_put(payload.get(), "check_types", mlvm_k_bool(check)));
    return payload;
}

} // namespace

int main()
{
    assert(mlvm_ir_get_level(nullptr) == MLVM_IR_INVALID);
    const auto registry = run("list_dialects");
    const auto *dialects = success(registry);
    assert(dialects->kind == MLVM_K_ARRAY && dialects->as.array.len == 3);
    assert(equals(get(dialects->as.array.items[0], "lowers_to"), "ccamr.semantic"));
    assert(equals(get(dialects->as.array.items[1], "lowers_to"), "ccamr.bytecode"));

    auto text = source("local x: Int64 = 20\n"
                       "local function f(y) if y > 0 then return x + y end return 0 end\n"
                       "return f(22)", true);
    auto ast = create("parse", nullptr, text.get());
    assert(mlvm_ir_get_level(ast.get()) == MLVM_IR_AST);
    text.reset();
    success(run("verify", ast.get()));
    assert(equals(get(success(run("project", ast.get())), "level"), "ast"));

    auto semantic = create("lower", ast.get());
    assert(mlvm_ir_get_level(semantic.get()) == MLVM_IR_SEMANTIC);
    assert(mlvm_ir_get_level(ast.get()) == MLVM_IR_AST);
    success(run("verify", semantic.get()));
    const auto semantic_projection = run("project", semantic.get());
    const auto *projection = success(semantic_projection);
    assert(equals(get(projection, "source_name"), "worker2.lua"));
    assert(get(projection, "functions")->as.array.len == 2);
    assert(get(projection, "constants")->as.array.len != 0);
    const auto *main_function = get(projection, "functions")->as.array.items[0];
    bool saw_constant_operand = false;
    const auto *blocks = get(main_function, "blocks");
    for (std::size_t i = 0; i < blocks->as.array.len; ++i) {
        const auto *instructions = get(blocks->as.array.items[i], "instructions");
        for (std::size_t j = 0; j < instructions->as.array.len; ++j) {
            const auto *instruction = instructions->as.array.items[j];
            if (equals(get(instruction, "op"), "loadk")) {
                const auto *operands = get(instruction, "operands");
                assert(operands->as.array.len == 2);
                assert(equals(get(operands->as.array.items[0], "role"), "register-write"));
                assert(equals(get(operands->as.array.items[1], "role"), "constant"));
                saw_constant_operand = true;
            }
        }
    }
    assert(saw_constant_operand);

    const auto package = run("serialize", semantic.get());
    auto decoded = create("deserialize", nullptr, success(package));
    const auto serialized_again = run("serialize", decoded.get());
    assert(equals(get(success(serialized_again), "bytes"), get(success(package), "bytes")->as.string));

    auto bytecode = create("lower", decoded.get());
    assert(mlvm_ir_get_level(bytecode.get()) == MLVM_IR_BYTECODE);
    success(run("verify", bytecode.get()));
    assert(equals(get(success(run("project", bytecode.get())), "level"), "bytecode"));
    const auto arithmetic = run("execute", bytecode.get());
    const auto *answer = success(arithmetic);
    assert(equals(get(answer, "type"), "i64"));
    assert(get(answer, "value")->as.integer == 42);
    failure(run("execute", semantic.get()));
    failure(run("serialize", bytecode.get()));

    Value corrupt(mlvm_k_clone(success(package)), mlvm_k_free);
    assert(corrupt);
    auto *hex = const_cast<char *>(get(corrupt.get(), "bytes")->as.string);
    hex[std::strlen(hex) - 1] = hex[std::strlen(hex) - 1] == '0' ? '1' : '0';
    mlvm_ir_module *output = nullptr;
    const auto bad_bytes = run("deserialize", nullptr, corrupt.get(), &output);
    assert(equals(get(failure(bad_bytes), "code"), "invalid-serialized-ir"));
    assert(!output);

    const auto type_error = run("parse", nullptr, source("local x: Int64 = 'text'", true).get(), &output);
    assert(equals(get(failure(type_error), "code"), "type-check"));
    assert(equals(get(failure(type_error), "source_name"), "worker2.lua"));
    assert(get(get(get(failure(type_error), "span"), "begin"), "line")->as.integer == 1);
    assert(!output);

    const auto syntax_error = run("parse", nullptr, source("goto missing").get(), &output);
    assert(equals(get(failure(syntax_error), "code"), "syntax"));
    failure(run("lower", bytecode.get(), nullptr, &output));
    assert(!output);

    ast = create("parse", nullptr, source("return 'a\\0b'").get());
    semantic = create("lower", ast.get());
    bytecode = create("lower", semantic.get());
    const auto execution = run("execute", bytecode.get());
    const auto *binary = success(execution);
    assert(equals(get(binary, "type"), "string"));
    assert(equals(get(binary, "encoding"), "hex"));
    assert(equals(get(binary, "value"), "610062"));

    ast = create("parse", nullptr, source("return {}").get());
    semantic = create("lower", ast.get());
    bytecode = create("lower", semantic.get());
    failure(run("execute", bytecode.get()));

    ast = create("parse", nullptr, source("return 1 + nil").get());
    semantic = create("lower", ast.get());
    bytecode = create("lower", semantic.get());
    const auto runtime_error = run("execute", bytecode.get());
    assert(equals(get(failure(runtime_error), "code"), "runtime"));
    assert(get(get(get(failure(runtime_error), "span"), "begin"), "line")->as.integer == 1);
}
