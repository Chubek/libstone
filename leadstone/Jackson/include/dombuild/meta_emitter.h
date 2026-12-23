#ifndef DOMBUILD_META_EMITTER_H
#define DOMBUILD_META_EMITTER_H

#include "dombuild.h"
#include "dombuild/types.h"
#include <string>
#include <vector>

namespace dombuild {

class Project;
class DependencyGraph;
class DiagnosticEngine;

class MetaEmitter {
public:
    MetaEmitter(Project &project, DiagnosticEngine &diag);
    ~MetaEmitter();

    bool emit(dombuild_backend_t backend, const std::string &output_dir);

    bool emit_make(const std::string &output_dir);
    bool emit_ninja(const std::string &output_dir);
    bool emit_cmake(const std::string &output_dir);
    bool emit_meson(const std::string &output_dir);
    bool emit_bazel(const std::string &output_dir);

private:
    Project &project_;
    DiagnosticEngine &diag_;

    std::string backend_name(dombuild_backend_t backend) const;

    std::string generate_makefile(const std::vector<BuildTarget> &targets) const;
    std::string generate_ninja_build(const std::vector<BuildTarget> &targets) const;
    std::string generate_cmake_lists(const std::vector<BuildTarget> &targets) const;
    std::string generate_meson_build(const std::vector<BuildTarget> &targets) const;
    std::string generate_bazel_build(const std::vector<BuildTarget> &targets) const;
};

} // namespace dombuild

#endif // DOMBUILD_META_EMITTER_H
