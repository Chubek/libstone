#include "pgo_pipeline.h"
#include "pgo_native.h"

#include "../ir/compiler_detail.hpp"
#include "../ir/compiler.h"

#include <utility>

namespace {

using namespace mlvm::ilkern::detail;

bool succeeded(const mlvm_k_value *result)
{
    return text(get(result, "status")) == "ok";
}

Value pipeline_result(Value value, const mlvm_k_value *failed = nullptr,
                      std::string_view stage = {})
{
    auto result = object();
    put(result.get(), "status", string(failed ? "error" : "ok"));
    put(result.get(), "operation", string("pgo_compile_amd64"));
    put(result.get(), "value", std::move(value));
    if (failed)
        put(result.get(), "stage", string(stage));
    put(result.get(), "diagnostics", failed ? clone(get(failed, "diagnostics")) : array());
    return result;
}

} // namespace

extern "C" mlvm_k_value *mlvm_pgo_compile_amd64(const mlvm_k_value *function,
                                               const mlvm_k_value *profile)
{
    try {
        const auto placement = owned(mlvm_pgo_place(function, profile));
        if (!succeeded(placement.get()))
            return pipeline_result(clone(nullptr), placement.get(), "place").release();
        const auto *placed = get(placement.get(), "value");

        const auto lowered = owned(mlvm_pgo_emit_amd64(get(placed, "function")));
        if (!succeeded(lowered.get()))
            return pipeline_result(clone(nullptr), lowered.get(), "lower").release();
        const auto *native = get(lowered.get(), "value");

        auto payload = object();
        put(payload.get(), "target", string("amd64"));
        put(payload.get(), "machine_ir", clone(get(native, "machine_ir")));
        auto options = object();
        put(options.get(), "operation", string("emit_object"));
        const auto emission = owned(mlvm_ilkern_run("ilkern.lowering.codegen_bridge",
                                                   payload.get(), options.get()));
        const auto *assembled = get(emission.get(), "result");
        if (!succeeded(assembled))
            return pipeline_result(clone(nullptr), assembled, "assemble").release();

        auto value = object();
        put(value.get(), "placement", clone(placed));
        put(value.get(), "native", clone(native));
        put(value.get(), "object", clone(get(get(assembled, "value"), "object")));
        return pipeline_result(std::move(value)).release();
    } catch (const std::exception &) {
        return nullptr;
    }
}
