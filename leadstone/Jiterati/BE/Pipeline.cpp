#include "Pipeline.hpp"

#include "ISA/IsaBackend.hpp"

#include <mutex>

namespace jiterati::be {
namespace {

struct Registry {
    std::mutex mutex;
    std::map<std::string, std::shared_ptr<BackendPipeline const>, std::less<>> targets;
};

Registry& registry() {
    static Registry instance;
    return instance;
}

class IRCompiler final : public ir::ICompiler {
public:
    IRCompiler(std::string target, std::shared_ptr<BackendPipeline const> pipeline,
               ir::ArtifactFormat format)
        : target_(std::move(target)), pipeline_(std::move(pipeline)), format_(format) {}

    std::string target() const override { return target_; }
    ir::ArtifactFormat format() const override { return format_; }

    ir::CompilationArtifact compile(ir::TACModule const& module, ir::CompileOptions options) override {
        ir::CompilationArtifact artifact{target_, format_};
        if (options.verify_input) artifact.diagnostics = ir::validate(module);
        if (!artifact.ok()) return artifact;

        try {
            MachineModule machine;
            if (options.optimize_tac) {
                ir::TACModule work = module;
                ir::peephole(work);
                machine = lower_to_machine_ir(work);
            } else {
                machine = lower_to_machine_ir(module);
            }
            artifact.text = emit_machine_assembly(std::move(machine), *pipeline_);
            artifact.bytes.assign(artifact.text.begin(), artifact.text.end());
        } catch (std::exception const& error) {
            artifact.diagnostics.push_back({ir::Diagnostic::Severity::Error, error.what(), {}, 0});
        }
        return artifact;
    }

private:
    std::string target_;
    std::shared_ptr<BackendPipeline const> pipeline_;
    ir::ArtifactFormat format_;
};

} // namespace

void prepare_machine_function(MachineFunction& function, BackendPipeline const& pipeline) {
    for (auto stage : {&pipeline.select_instructions, &pipeline.schedule_instructions,
                       &pipeline.allocate_registers, &pipeline.finalize_instructions}) {
        if (*stage) (*stage)(function);
    }
}

std::string emit_machine_assembly(MachineModule module, BackendPipeline const& pipeline) {
    if (!pipeline.emit_assembly) throw std::runtime_error("backend does not support assembly emission");
    for (auto& function : module.functions) prepare_machine_function(function, pipeline);
    return pipeline.emit_assembly(module);
}

std::unique_ptr<CompiledFunction> compile_machine_function(Function const& function,
                                                          BackendPipeline const& pipeline) {
    return compile_machine_function(lower_to_machine_ir(function), pipeline);
}

std::unique_ptr<CompiledFunction> compile_machine_function(MachineFunction function,
                                                          BackendPipeline const& pipeline) {
    if (!pipeline.emit_executable) throw std::runtime_error("backend does not support executable emission");
    prepare_machine_function(function, pipeline);
    return pipeline.emit_executable(function);
}

bool register_backend(std::string target, BackendPipeline pipeline) {
    if (target.empty() || (!pipeline.emit_assembly && !pipeline.emit_executable))
        throw std::invalid_argument("backend registration requires a target id and an emitter");
    if (isa::find_isa_target(target)) return false;
    auto entry = std::make_shared<BackendPipeline const>(std::move(pipeline));
    auto& registered = registry();
    std::lock_guard<std::mutex> lock(registered.mutex);
    return registered.targets.try_emplace(std::move(target), std::move(entry)).second;
}

std::shared_ptr<BackendPipeline const> find_backend_pipeline(std::string_view target) {
    static auto const amd64 = std::make_shared<BackendPipeline const>(amd64::machine_pipeline());
    static auto const aarch64 = std::make_shared<BackendPipeline const>(aarch64::machine_pipeline());
    static auto const rv64 = std::make_shared<BackendPipeline const>(rv64::machine_pipeline());
    static auto const wasm = std::make_shared<BackendPipeline const>(wasm::machine_pipeline());
    if (auto const* isa_target = isa::find_isa_target(target)) {
        auto id = std::string_view(isa_target->id);
        if (id == "amd64") return amd64;
        if (id == "aarch64") return aarch64;
        if (id == "rv64") return rv64;
        if (id == "wasm") return wasm;
        return std::make_shared<BackendPipeline const>(isa::machine_pipeline(id));
    }
    auto& registered = registry();
    std::lock_guard<std::mutex> lock(registered.mutex);
    auto it = registered.targets.find(target);
    return it == registered.targets.end() ? nullptr : it->second;
}

MachineBackend::MachineBackend(std::string target, std::shared_ptr<BackendPipeline const> pipeline)
    : target_(std::move(target)), pipeline_(std::move(pipeline)) {
    if (!pipeline_) throw std::invalid_argument("machine backend requires a pipeline");
}

std::string MachineBackend::target_id() const { return target_; }

std::unique_ptr<CompiledFunction> MachineBackend::compile_function(Function& fn) {
    return compile_machine_function(fn, *pipeline_);
}

std::string MachineBackend::emit_assembly(Function& fn) {
    return emit_machine_assembly({fn.name(), {lower_to_machine_ir(fn)}}, *pipeline_);
}

std::unique_ptr<AssemblerContext> MachineBackend::create_assembler_context() { return nullptr; }
ABI& MachineBackend::abi() { throw std::logic_error("machine backend has no legacy ABI interface"); }
RegAllocator& MachineBackend::allocator() { throw std::logic_error("machine backend has no legacy allocator"); }

std::unique_ptr<ir::ICompiler> make_ir_compiler(std::string target,
                                             std::shared_ptr<BackendPipeline const> pipeline,
                                             ir::ArtifactFormat format) {
    if (!pipeline || !pipeline->emit_assembly) return nullptr;
    return std::make_unique<IRCompiler>(std::move(target), std::move(pipeline), format);
}

} // namespace jiterati::be

namespace jiterati::ir {

std::unique_ptr<ICompiler> create_ir_compiler(std::string_view target) {
    auto format = target == "wasm" ? ArtifactFormat::IRText : ArtifactFormat::Assembly;
    return be::make_ir_compiler(std::string(target), be::find_backend_pipeline(target), format);
}

} // namespace jiterati::ir
