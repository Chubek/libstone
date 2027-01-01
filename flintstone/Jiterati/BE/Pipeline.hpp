#ifndef JITERATI_BE_PIPELINE_HPP_INCLUDED
#define JITERATI_BE_PIPELINE_HPP_INCLUDED

#include "Jiterati-BE.hpp"
#include "IR/ICompiler.hpp"

namespace jiterati::be {

std::unique_ptr<ir::ICompiler> make_ir_compiler(std::string target,
                                             std::shared_ptr<BackendPipeline const> pipeline,
                                             ir::ArtifactFormat format);

namespace amd64 { BackendPipeline machine_pipeline(); }
namespace aarch64 { BackendPipeline machine_pipeline(); }
namespace rv64 { BackendPipeline machine_pipeline(); }
namespace wasm { BackendPipeline machine_pipeline(); }
namespace isa { BackendPipeline machine_pipeline(std::string_view target); }

} // namespace jiterati::be

#endif
