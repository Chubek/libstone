#include "../SDK/ldemiurge.h"
#include <MLVM/ir/ir.h>
#include <MLVM/ilkern/detail.hpp>
#include <ccamr/serialize.hpp>
#include <ccamr/vm.hpp>
#include <charconv>
#include <cstring>

namespace {
namespace k = mlvm::ilkern::detail;
using Module = std::unique_ptr<mlvm_ir_module, decltype(&mlvm_ir_free)>;
thread_local std::string last_error;
thread_local demiurge_host host = nullptr;

char *copy(const std::string& value) {
    if (value.find('\0') != std::string::npos)
        throw std::invalid_argument("embedded NUL in result");
    auto result = new char[value.size()+1];
    std::copy_n(value.c_str(), value.size()+1, result);
    return result;
}

k::Value operation(const char *op, const mlvm_ir_module *input,
                   const mlvm_k_value *payload, mlvm_ir_module **output) {
    auto result = k::owned(mlvm_ir_run(op, input, payload, output));
    if (k::text(k::get(result.get(), "status")) != "ok") {
        std::string error(op);
        for (auto *diag : k::items(k::get(result.get(), "diagnostics")))
            error += ": " + std::string(k::text(k::get(diag, "message")));
        throw std::runtime_error(error);
    }
    return result;
}

ccamr::Value dispatch(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span) {
    std::vector<int64_t> operands;
    for (const auto& a : args)
        operands.push_back(std::get<int64_t>(a.storage()));
    auto answer = host(operands.data(), operands.size());
    if (answer < 0) throw std::runtime_error("host operation failed");
    return ccamr::Value(answer);
}
}

extern "C" const char *demiurge_error() { return last_error.c_str(); }
extern "C" void demiurge_free(char *s) { delete[] s; }

extern "C" char *demiurge_script(const char *source) try {
    if (!source) throw std::invalid_argument("null script");
    auto result = ccamr::run_named(source, "=Demiurge");
    if (!result.is_string()) throw std::runtime_error("expected a string from CCAMR");
    return copy(*result.as_string());
} catch (const std::exception& e) { last_error=e.what(); return nullptr; }

extern "C" char *demiurge_compile(const char *source) try {
    if (!source) throw std::invalid_argument("null source");
    auto payload = k::object();
    k::put(payload.get(), "source", k::string(source));
    k::put(payload.get(), "source_name", k::string("=demiurge.graph.v1"));
    mlvm_ir_module *a = nullptr, *s = nullptr;
    operation("parse", nullptr, payload.get(), &a);
    Module ast(a, mlvm_ir_free);
    operation("lower", ast.get(), nullptr, &s);
    Module semantic(s, mlvm_ir_free);
    operation("verify", s, nullptr, nullptr);
    auto result = operation("serialize", s, nullptr, nullptr);
    return copy(std::string(k::text(k::get(k::get(result.get(),"value"),"bytes"))));
} catch (const std::exception& e) { last_error=e.what(); return nullptr; }

extern "C" int demiurge_execute(const char *hex, demiurge_host callback) try {
    if (!hex || !callback) throw std::invalid_argument("missing module or host");
    std::string_view text(hex);
    if (text.size()%2) throw std::invalid_argument("invalid hex length");
    std::vector<uint8_t> bytes(text.size()/2);
    for (size_t i=0; i<bytes.size(); ++i) {
        auto p = text.data()+2*i;
        auto r = std::from_chars(p,p+2,bytes[i],16);
        if (r.ec != std::errc{} || r.ptr != p+2) throw std::invalid_argument("invalid hex");
    }
    auto decoded = ccamr::ir::deserialize(bytes);
    if (!decoded.ok() || !ccamr::ir::verify(decoded.module).ok())
        throw std::invalid_argument("invalid MLVM semantic module");
    auto program = ccamr::compile_module(decoded.module);
    ccamr::verify(program);
    ccamr::State state(ccamr::StateOptions{});
    state.register_function("dispatch", dispatch);
    struct Restore { demiurge_host old; ~Restore(){ host=old; } } restore{host};
    host=callback;
    ccamr::state_execute_retained(state,program);
    return 0;
} catch (const std::exception& e) { last_error=e.what(); return -1; }
