#pragma once
#include "../libir/ControlFlowGraph.hpp"

namespace firestone::sema {

struct SemanticStageResult { std::string name; ir::Diagnostics diagnostics; };
struct SemanticReport {
    std::vector<SemanticStageResult> stages;
    bool ok() const {
        for (const auto& stage : stages) if (!stage.diagnostics.empty()) return false;
        return true;
    }
    ir::Diagnostics flatten() const {
        ir::Diagnostics out;
        for (const auto& stage : stages)
            out.insert(out.end(), stage.diagnostics.begin(), stage.diagnostics.end());
        return out;
    }
};

// Ordered, caller-selected, read-only checking. Checks may capture resolvers
// or policies; keep referenced state alive. Exceptions propagate to callers.
class SemanticPipeline {
public:
    using Check = std::function<ir::Diagnostics(const ir::ControlFlowGraph&)>;
    void add(std::string name, Check check) {
        if (name.empty() || !check) throw std::invalid_argument("invalid semantic stage");
        for (const auto& stage : stages_) if (stage.first == name)
            throw std::invalid_argument("duplicate semantic stage: " + name);
        stages_.emplace_back(std::move(name), std::move(check));
    }
    SemanticReport run(const ir::ControlFlowGraph& cfg, bool stop_on_diagnostics = false) const {
        SemanticReport out;
        for (const auto& stage : stages_) {
            out.stages.push_back({stage.first, stage.second(cfg)});
            if (stop_on_diagnostics && !out.stages.back().diagnostics.empty()) break;
        }
        return out;
    }
private:
    std::vector<std::pair<std::string, Check>> stages_;
};

} // namespace firestone::sema
