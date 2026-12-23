#ifndef DOMBUILD_BINDLET_BRIDGE_H
#define DOMBUILD_BINDLET_BRIDGE_H

#include "dombuild/types.h"
#include <string>
#include <vector>
#include <memory>

namespace dombuild {

class BindletBridge {
public:
    BindletBridge();
    ~BindletBridge();

    bool init(const std::string &domainlet_path);
    void shutdown();

    bool load_kernel(const std::string &module_name, const std::string &class_name);
    bool execute_kernel(const std::string &operation, const StringMap &params,
                        StringMap &out_results);

    bool build_graph(const std::vector<BuildTarget> &targets);
    bool run_executor(const StringList &target_names);
    bool emit_backend(const std::string &backend, const std::string &output_dir);

    bool invalidate_cache(const std::string &fingerprint);
    bool lookup_cache(const std::string &fingerprint, bool &out_found);

    StringList get_errors() const { return errors_; }
    StringList get_warnings() const { return warnings_; }

private:
    bool initialized_ = false;
    StringList errors_;
    StringList warnings_;
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace dombuild

#endif // DOMBUILD_BINDLET_BRIDGE_H
