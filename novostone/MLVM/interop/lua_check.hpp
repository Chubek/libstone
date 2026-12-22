#pragma once

#include "../ir/ir.h"
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace mlvm::interop {

// Parse, lower and verify using MLVM's CCAMR IR adapter. No source is run.
// The MLVM value API transports NUL-terminated strings, so reject embedded NUL.
inline void check_lua(std::string_view source) {
    if (source.find('\0') != source.npos)
        throw std::invalid_argument("Lua source contains NUL");
    using Value = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;
    using Module = std::unique_ptr<mlvm_ir_module, decltype(&mlvm_ir_free)>;
    Value payload(mlvm_k_new(MLVM_K_OBJECT), mlvm_k_free);
    if (!payload || !mlvm_k_put(payload.get(), "source", mlvm_k_string(std::string(source).c_str())))
        throw std::bad_alloc();
    auto invoke = [](const char *op, const mlvm_ir_module *input,
                     const mlvm_k_value *data, mlvm_ir_module **output) {
        Value reply(mlvm_ir_run(op, input, data, output), mlvm_k_free);
        if (!reply) throw std::bad_alloc();
        const auto *status = mlvm_k_get(reply.get(), "status");
        if (status && status->kind == MLVM_K_STRING &&
            std::string_view(status->as.string) == "ok") return;
        const auto *diagnostics = mlvm_k_get(reply.get(), "diagnostics");
        if (diagnostics && diagnostics->kind == MLVM_K_ARRAY && diagnostics->as.array.len) {
            const auto *message = mlvm_k_get(diagnostics->as.array.items[0], "message");
            if (message && message->kind == MLVM_K_STRING)
                throw std::runtime_error(message->as.string);
        }
        throw std::runtime_error("MLVM IR operation failed");
    };
    mlvm_ir_module *raw = nullptr;
    invoke("parse", nullptr, payload.get(), &raw);
    Module ast(raw, mlvm_ir_free);
    raw = nullptr;
    invoke("lower", ast.get(), nullptr, &raw);
    Module semantic(raw, mlvm_ir_free);
    invoke("verify", semantic.get(), nullptr, nullptr);
}
}
