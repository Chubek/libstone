#include "dombuild/project.h"
#include "dombuild/buildlet.h"

#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <functional>
#include <unordered_set>

namespace dombuild {

namespace fs = std::filesystem;

static std::string getenv_or(const char *key, const char *fallback) {
    const char *val = std::getenv(key);
    if (val && *val) return val;
    return fallback;
}

static bool is_bare_filename(const std::string &path) {
    return !path.empty() && path.find('/') == std::string::npos && path.find('\\') == std::string::npos;
}

static std::string sanitize_path_component(const std::string &path) {
    std::string out;
    out.reserve(path.size());
    for (char c : path) {
        if (c == '/' || c == '\\') out.push_back('_');
        else if (c == ':') out.push_back('_');
        else out.push_back(c);
    }
    return out;
}

static void plan_actions_for_target(BuildTarget &t, const std::string &project_root) {
    if (!t.actions.empty()) return;

    std::string lang = t.language;
    if (lang.empty()) lang = "c";

    if (t.kind == DOMBUILD_KIND_PHONY) {
        return;
    }

    if (t.outputs.empty()) {
        if (t.kind == DOMBUILD_KIND_EXECUTABLE || t.kind == DOMBUILD_KIND_TEST ||
            t.kind == DOMBUILD_KIND_BENCHMARK || t.kind == DOMBUILD_KIND_EXAMPLE) {
            t.outputs.push_back("build/direct/" + t.name);
        } else if (t.kind == DOMBUILD_KIND_STATIC_LIBRARY) {
            t.outputs.push_back("build/direct/lib" + t.name + ".a");
        } else if (t.kind == DOMBUILD_KIND_SHARED_LIBRARY) {
            t.outputs.push_back("build/direct/lib" + t.name + ".so");
        }
    } else {
        for (auto &out : t.outputs) {
            if (is_bare_filename(out)) {
                out = "build/direct/" + out;
            }
        }
    }

    const std::string out_primary = t.outputs.empty() ? std::string() : t.outputs.front();

    if (lang == "python") {
        // Python targets are typically interpreted; default to no build actions.
        return;
    }

    if (lang == "rust") {
        if (t.sources.empty()) return;
        BuildAction action;
        action.kind = (t.kind == DOMBUILD_KIND_STATIC_LIBRARY || t.kind == DOMBUILD_KIND_SHARED_LIBRARY) ? "rustc-lib" : "rustc";
        std::string rustc = getenv_or("RUSTC", "rustc");
        action.argv = {rustc, t.sources.front()};
        if (t.kind == DOMBUILD_KIND_STATIC_LIBRARY) action.argv.insert(action.argv.end(), {"--crate-type", "staticlib"});
        if (t.kind == DOMBUILD_KIND_SHARED_LIBRARY) action.argv.insert(action.argv.end(), {"--crate-type", "cdylib"});
        action.argv.insert(action.argv.end(), t.compile_options.begin(), t.compile_options.end());
        if (!out_primary.empty()) {
            action.argv.push_back("-o");
            action.argv.push_back(out_primary);
            action.outputs.push_back(out_primary);
        }
        action.inputs.push_back(t.sources.front());
        action.cwd = project_root;
        t.actions.push_back(std::move(action));
        return;
    }

    const bool is_cpp = (lang == "cpp" || lang == "c++" || lang == "cxx");
    const std::string compiler = is_cpp ? getenv_or("CXX", "c++") : getenv_or("CC", "cc");
    const std::string archiver = getenv_or("AR", "ar");

    std::vector<std::string> objects;
    objects.reserve(t.sources.size());

    for (const auto &src : t.sources) {
        const std::string obj = "build/tmp/" + sanitize_path_component(t.name) + "/" +
                                sanitize_path_component(src) + ".o";
        objects.push_back(obj);

        BuildAction compile;
        compile.kind = "compile";
        compile.cwd = project_root;
        compile.argv = {compiler};
        if (t.kind == DOMBUILD_KIND_SHARED_LIBRARY || t.kind == DOMBUILD_KIND_OBJECT_LIBRARY)
            compile.argv.push_back("-fPIC");
        compile.argv.insert(compile.argv.end(), t.compile_options.begin(), t.compile_options.end());
        for (const auto &inc : t.public_include_dirs) {
            compile.argv.push_back("-I" + fs::absolute(fs::path(project_root) / inc).string());
        }
        for (const auto &inc : t.private_include_dirs) {
            compile.argv.push_back("-I" + fs::absolute(fs::path(project_root) / inc).string());
        }
        for (const auto &def : t.defines) {
            compile.argv.push_back("-D" + def);
        }
        compile.argv.push_back("-c");
        compile.argv.push_back(fs::absolute(fs::path(project_root) / src).string());
        compile.argv.push_back("-o");
        compile.argv.push_back(obj);
        compile.depfile = obj + ".d";
        compile.argv.insert(compile.argv.end(), {"-MMD", "-MF", compile.depfile, "-MQ", fs::absolute(fs::path(project_root) / obj).string()});
        compile.inputs.push_back(src);
        compile.inputs.insert(compile.inputs.end(), t.headers.begin(), t.headers.end());
        compile.outputs.push_back(obj);
        compile.outputs.push_back(compile.depfile);
        t.actions.push_back(std::move(compile));
    }

    if (objects.empty()) return;
    if (t.kind == DOMBUILD_KIND_OBJECT_LIBRARY) { t.outputs = objects; return; }

    if (t.kind == DOMBUILD_KIND_STATIC_LIBRARY) {
        if (out_primary.empty()) return;
        BuildAction ar;
        ar.kind = "archive";
        ar.cwd = project_root;
        ar.argv = {archiver, "rcs", out_primary};
        for (const auto &obj : objects) {
            ar.argv.push_back(obj);
            ar.inputs.push_back(obj);
        }
        ar.outputs.push_back(out_primary);
        t.actions.push_back(std::move(ar));
        return;
    }

    if (t.kind == DOMBUILD_KIND_EXECUTABLE || t.kind == DOMBUILD_KIND_SHARED_LIBRARY ||
        t.kind == DOMBUILD_KIND_TEST || t.kind == DOMBUILD_KIND_BENCHMARK || t.kind == DOMBUILD_KIND_EXAMPLE) {
        if (out_primary.empty()) return;
        BuildAction link;
        link.kind = "link";
        link.cwd = project_root;
        link.argv = {compiler};
        if (t.kind == DOMBUILD_KIND_SHARED_LIBRARY) {
            link.argv.push_back("-shared");
        }
        for (const auto &obj : objects) {
            link.argv.push_back(obj);
            link.inputs.push_back(obj);
        }
        link.argv.push_back("-o");
        link.argv.push_back(out_primary);
        link.outputs.push_back(out_primary);
        link.argv.insert(link.argv.end(), t.link_options.begin(), t.link_options.end());
        t.actions.push_back(std::move(link));
        return;
    }
}

Project::Project(const ProjectOptions &opts) : options_(opts) {}

Project::~Project() = default;

void Project::add_buildlet(std::unique_ptr<Buildlet> buildlet) {
    buildlets_.push_back(std::move(buildlet));
}

std::vector<std::unique_ptr<Buildlet>> Project::take_buildlets() {
    return std::move(buildlets_);
}

Buildlet *Project::find_buildlet(const std::string &name) {
    for (auto &b : buildlets_) {
        if (b->name() == name) return b.get();
    }
    return nullptr;
}

void Project::add_target(const BuildTarget &target) {
    targets_.push_back(target);
}

void Project::set_import(const std::string &path, const std::string &alias) {
    imports_[alias.empty() ? path : alias] = path;
}

std::string Project::effective_root() const {
    if (!root_dir_.empty()) return root_dir_;
    if (!file_path_.empty()) {
        std::error_code ec;
        fs::path parent = fs::absolute(file_path_, ec).parent_path();
        if (!ec && !parent.empty()) return parent.string();
    }
    return ".";
}

void Project::materialize_targets() {
    targets_.clear();
    const std::string root = effective_root();
    for (const auto &b : buildlets_) {
        if (!b) continue;
        BuildTarget t = b->to_target();
        if (t.language.empty()) t.language = options_.overarching_language;
        auto standard = options_.variables.find("profile." + t.language + ".standard");
        if (standard != options_.variables.end()) t.compile_options.push_back("-std=" + standard->second);
        targets_.push_back(std::move(t));
    }
    // Public include paths and headers propagate across dependency edges.
    for (size_t pass = 0; pass < targets_.size(); ++pass) {
        for (auto &t : targets_) {
            for (const auto &dep : t.dependencies) {
                for (const auto &upstream : targets_) {
                    if (upstream.name != dep) continue;
                    for (const auto &inc : upstream.public_include_dirs)
                        if (std::find(t.public_include_dirs.begin(), t.public_include_dirs.end(), inc) == t.public_include_dirs.end()) t.public_include_dirs.push_back(inc);
                    for (const auto &header : upstream.headers)
                        if (std::find(t.headers.begin(), t.headers.end(), header) == t.headers.end()) t.headers.push_back(header);
                }
            }
        }
    }
    for (auto &t : targets_) plan_actions_for_target(t, root);
    for (auto &t : targets_) {
        for (auto &action : t.actions) {
            if (action.kind != "link") continue;
            StringList libraries;
            std::unordered_set<std::string> visited;
            std::function<void(const std::string &)> collect = [&](const std::string &name) {
                if (!visited.insert(name).second) return;
                for (const auto &dep : targets_) {
                    if (dep.name != name) continue;
                    if (dep.kind == DOMBUILD_KIND_STATIC_LIBRARY || dep.kind == DOMBUILD_KIND_SHARED_LIBRARY || dep.kind == DOMBUILD_KIND_OBJECT_LIBRARY)
                        libraries.insert(libraries.end(), dep.outputs.begin(), dep.outputs.end());
                    for (const auto &nested : dep.dependencies) collect(nested);
                }
            };
            for (const auto &dep : t.dependencies) collect(dep);
            auto position = std::find(action.argv.begin(), action.argv.end(), "-o");
            action.argv.insert(position, libraries.begin(), libraries.end());
            action.inputs.insert(action.inputs.end(), libraries.begin(), libraries.end());
        }
    }
}

} // namespace dombuild
