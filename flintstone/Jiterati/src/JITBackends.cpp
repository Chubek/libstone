/** @file src/JITBackends.cpp
 *  @brief Backend factory for the easy JIT session API.
 *
 *  Hand-written targets share the CLI's MachineIR pipelines. Other targets
 *  may use the ISA adapter or a pipeline registered by the SDK.
 */
#include "Jiterati-JIT.hpp"

#include "BE/AMD64/Backend.hpp"
#include "BE/ISA/IsaBackend.hpp"

namespace jiterati::jit {

std::unique_ptr<Backend> make_backend(std::string_view target) {
    if (auto const* descriptor = be::isa::find_isa_target(target)) {
        auto id = std::string_view(descriptor->id);
        if (id == "amd64") return std::make_unique<be::AMD64Backend>();
        if (id != "aarch64" && id != "rv64" && id != "wasm") return be::isa::create_isa_backend(id);
    }
    if (auto pipeline = be::find_backend_pipeline(target))
        return std::make_unique<be::MachineBackend>(std::string(target), std::move(pipeline));
    return nullptr;
}

} // namespace jiterati::jit
