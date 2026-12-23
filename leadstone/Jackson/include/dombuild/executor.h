#ifndef DOMBUILD_EXECUTOR_H
#define DOMBUILD_EXECUTOR_H

#include "dombuild/types.h"
#include <memory>
#include <vector>
#include <string>

namespace dombuild {

class Project;
class DependencyGraph;
class DiagnosticEngine;
class BindletBridge;
class Cache;

class Executor {
public:
    Executor(Project &project, BindletBridge &bridge, DiagnosticEngine &diag);
    ~Executor();

    bool build(const StringList &target_names);
    bool build_default();

    const std::vector<dombuild_diagnostic_t> &diagnostics() const;

    void set_cache(Cache *cache) { cache_ = cache; }
    void set_jobs(int jobs) { jobs_ = jobs; }
    void set_keep_going(bool kg) { keep_going_ = kg; }
    void set_verbose(bool v) { verbose_ = v; }
    void set_dry_run(bool v) { dry_run_ = v; }

private:
    Project &project_;
    BindletBridge &bridge_;
    DiagnosticEngine &diag_;
    Cache *cache_ = nullptr;
    int jobs_ = 1;
    bool keep_going_ = false;
    bool verbose_ = false;
    bool dry_run_ = false;

    std::unique_ptr<DependencyGraph> dep_graph_;

    bool resolve_dependencies(const StringList &target_names);
    bool execute_actions(const std::vector<BuildAction> &actions);
    bool execute_action(const BuildAction &action);
    bool is_stale(const BuildTarget &target);
};

} // namespace dombuild

#endif // DOMBUILD_EXECUTOR_H
