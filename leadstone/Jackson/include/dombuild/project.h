#ifndef DOMBUILD_PROJECT_H
#define DOMBUILD_PROJECT_H

#include "dombuild/types.h"
#include <memory>
#include <vector>

namespace dombuild {

class Buildlet;

class Project {
public:
    explicit Project(const ProjectOptions &opts);
    ~Project();

    const std::string &name() const { return options_.name; }
    const std::string &language() const { return options_.overarching_language; }
    dombuild_mode_t mode() const { return options_.mode; }
    ProjectOptions &options() { return options_; }
    const ProjectOptions &options() const { return options_; }

    void set_mode(dombuild_mode_t mode) { options_.mode = mode; }
    void set_meta_backend(dombuild_backend_t backend) { options_.meta_backend = backend; }

    void add_buildlet(std::unique_ptr<Buildlet> buildlet);
    Buildlet *find_buildlet(const std::string &name);
    const std::vector<std::unique_ptr<Buildlet>> &buildlets() const { return buildlets_; }
    int buildlet_count() const { return static_cast<int>(buildlets_.size()); }
    const std::vector<std::unique_ptr<Buildlet>> &builtlets() const { return buildlets_; }
    int builtlet_count() const { return buildlet_count(); }
    std::vector<std::unique_ptr<Buildlet>> take_buildlets();

    void add_target(const BuildTarget &target);
    const std::vector<BuildTarget> &targets() const { return targets_; }

    void set_hermetic_policy(const HermeticPolicy &policy) { hermetic_ = policy; }
    const HermeticPolicy &hermetic_policy() const { return hermetic_; }

    void set_toolchain(const Toolchain &tc) { toolchain_ = tc; }
    const Toolchain &toolchain() const { return toolchain_; }

    const std::vector<std::string> &default_targets() const { return options_.default_targets; }

    void set_import(const std::string &path, const std::string &alias);
    const StringMap &imports() const { return imports_; }

    void set_root(const std::string &root) { root_dir_ = root; }
    const std::string &root_dir() const { return root_dir_; }

    std::string effective_root() const;

    void set_file_path(const std::string &path) { file_path_ = path; }
    const std::string &file_path() const { return file_path_; }

    void materialize_targets();
    std::vector<BuildTarget> &targets_mut() { return targets_; }

private:
    ProjectOptions options_;
    std::vector<std::unique_ptr<Buildlet>> buildlets_;
    std::vector<BuildTarget> targets_;
    HermeticPolicy hermetic_;
    Toolchain toolchain_;
    StringMap imports_;
    std::string root_dir_;
    std::string file_path_;
};

} // namespace dombuild

#endif // DOMBUILD_PROJECT_H
