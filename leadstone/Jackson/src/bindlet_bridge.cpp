#include "dombuild/bindlet_bridge.h"
#if DOMBUILD_WITH_BINDLETS
#include "bindlets/bindlets.h"
#endif
#include <cstring>

namespace dombuild {

class BindletBridge::Impl {
public:
    bool init_runtime(const std::string &domainlet_path) {
#if DOMBUILD_WITH_BINDLETS
        int rc = bindlets_init_runtime(domainlet_path.c_str());
        return rc == 0;
#else
        (void)domainlet_path;
        return true;
#endif
    }

    void shutdown_runtime() {
#if DOMBUILD_WITH_BINDLETS
        bindlets_shutdown_runtime();
#endif
    }

    bool load_kernel(const std::string &module_name, const std::string &class_name) {
#if DOMBUILD_WITH_BINDLETS
        bindlet_t *handle = nullptr;
        int rc = bindlets_create(&handle, module_name.c_str(), class_name.c_str());
        if (rc != 0 || !handle) return false;

        c_domainlet_info_t *info = nullptr;
        rc = bindlets_probe(handle, &info);
        if (rc == 0 && info) {
            bindlets_free_info(info);
        }
        bindlets_destroy(handle);
        return rc == 0;
#else
        (void)module_name; (void)class_name;
        errors_.push_back("Domainlet integration was disabled at build time");
        return false;
#endif
    }

    bool execute(const std::string &module_name, const std::string &class_name,
                 const StringMap &params, StringMap &out_results) {
        (void)out_results;
#if DOMBUILD_WITH_BINDLETS
        bindlet_t *handle = nullptr;
        int rc = bindlets_create(&handle, module_name.c_str(), class_name.c_str());
        if (rc != 0 || !handle) return false;

        std::vector<const char *> keys, values;
        for (const auto &kv : params) {
            keys.push_back(kv.first.c_str());
            values.push_back(kv.second.c_str());
        }

        c_analysis_issue_t *issues = nullptr;
        int issue_count = 0;
        c_bindlet_error_detail_t *err = nullptr;

        rc = bindlets_execute(handle, nullptr, nullptr, nullptr,
                              keys.data(), values.data(), static_cast<int>(keys.size()),
                              nullptr, 0, nullptr, nullptr, 0,
                              &issues, &issue_count, &err);

        if (rc == 0) {
            bindlets_free_issues(issues, issue_count);
        }
        if (err) {
            errors_.push_back(err->message ? err->message : "unknown error");
            bindlets_free_error(err);
        }

        bindlets_destroy(handle);
        return rc == 0;
#else
        (void)module_name; (void)class_name; (void)params;
        errors_.push_back("Domainlet integration was disabled at build time");
        return false;
#endif
    }

    StringList errors_;
    StringList warnings_;
};

BindletBridge::BindletBridge() : impl_(std::make_unique<Impl>()) {}
BindletBridge::~BindletBridge() = default;

bool BindletBridge::init(const std::string &domainlet_path) {
    initialized_ = impl_->init_runtime(domainlet_path);
    return initialized_;
}

void BindletBridge::shutdown() {
    if (initialized_) {
        impl_->shutdown_runtime();
        initialized_ = false;
    }
}

bool BindletBridge::load_kernel(const std::string &module_name, const std::string &class_name) {
    return impl_->load_kernel(module_name, class_name);
}

bool BindletBridge::execute_kernel(const std::string &operation, const StringMap &params,
                                    StringMap &out_results) {
    return impl_->execute("domainlet.buildsys." + operation, operation, params, out_results);
}

bool BindletBridge::build_graph(const std::vector<BuildTarget> &targets) {
    StringMap params;
    params["target_count"] = std::to_string(targets.size());
    for (size_t i = 0; i < targets.size(); ++i) {
        params["target_" + std::to_string(i)] = targets[i].name;
    }
    StringMap dummy;
    return impl_->execute("domainlet.buildsys.dep_graph", "DepGraph", params, dummy);
}

bool BindletBridge::run_executor(const StringList &target_names) {
    StringMap params;
    for (size_t i = 0; i < target_names.size(); ++i) {
        params["target_" + std::to_string(i)] = target_names[i];
    }
    StringMap dummy;
    return impl_->execute("domainlet.buildsys.executor", "Executor", params, dummy);
}

bool BindletBridge::emit_backend(const std::string &backend, const std::string &output_dir) {
    StringMap params;
    params["backend"] = backend;
    params["output_dir"] = output_dir;
    StringMap dummy;
    return impl_->execute("domainlet.buildsys." + backend, backend, params, dummy);
}

bool BindletBridge::invalidate_cache(const std::string &fingerprint) {
    StringMap params;
    params["fingerprint"] = fingerprint;
    StringMap dummy;
    return impl_->execute("domainlet.buildsys.cache", "Cache", params, dummy);
}

bool BindletBridge::lookup_cache(const std::string &fingerprint, bool &out_found) {
    StringMap params;
    params["fingerprint"] = fingerprint;
    StringMap results;
    bool ok = impl_->execute("domainlet.buildsys.cache", "Cache", params, results);
    out_found = (results.find("found") != results.end() && results["found"] == "true");
    return ok;
}

} // namespace dombuild
