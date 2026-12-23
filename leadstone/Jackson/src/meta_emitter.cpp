#include "dombuild/meta_emitter.h"
#include "dombuild/project.h"
#include "dombuild/diagnostics.h"
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <filesystem>
#include <algorithm>
#include "dombuild/hermetic.h"
#include "dombuild/dep_graph.h"

namespace dombuild {

namespace {
std::string shell_quote(const std::string &value) {
    std::string out = "'";
    for (char c : value) out += c == '\'' ? "'\\''" : std::string(1, c);
    return out + "'";
}
std::string replace_char(const std::string &value, char character, const std::string &replacement) {
    std::string out;
    for (char c : value) out += c == character ? replacement : std::string(1, c);
    return out;
}
std::string make_path(const std::string &value) {
    auto out = replace_char(value, '$', "$$");
    out = replace_char(out, ' ', "\\ ");
    out = replace_char(out, '#', "\\#");
    return replace_char(out, ':', "\\:");
}
std::string ninja_path(const std::string &value) {
    auto out = replace_char(value, '$', "$$");
    out = replace_char(out, ' ', "$ ");
    return replace_char(out, ':', "$:");
}
std::string absolute_path(const Project &p, const std::string &path) {
    return std::filesystem::absolute(std::filesystem::path(p.effective_root()) / path).lexically_normal().string();
}
std::string action_command(const Project &p, const BuildAction &a) {
    std::string cwd = absolute_path(p, a.cwd.empty() ? "." : a.cwd);
    std::string out = "cd " + shell_quote(cwd) + " && ";
    if (!a.outputs.empty()) {
        out += "mkdir -p";
        for (const auto &path : a.outputs) out += " " + shell_quote(std::filesystem::path(absolute_path(p, path)).parent_path().string());
        out += " && ";
    }
    HermeticChecker checker; checker.set_policy(p.hermetic_policy());
    StringMap env = checker.is_clean_environment() ? checker.build_clean_environment() : StringMap{};
    for (const auto &kv : a.env) env[kv.first] = kv.second;
    out += checker.is_clean_environment() ? "env -i" : "env";
    std::vector<std::pair<std::string, std::string>> sorted(env.begin(), env.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto &kv : sorted) out += " " + shell_quote(kv.first + "=" + kv.second);
    for (const auto &arg : a.argv) out += " " + shell_quote(arg);
    return out;
}
StringList action_outputs(const Project &p, const BuildTarget &t, size_t i) {
    StringList out;
    for (const auto &path : t.actions[i].outputs) out.push_back(absolute_path(p, path));
    if (out.empty()) out.push_back("__dombuild_" + t.name + "_" + std::to_string(i));
    return out;
}
}

MetaEmitter::MetaEmitter(Project &project, DiagnosticEngine &diag)
    : project_(project), diag_(diag) {}

MetaEmitter::~MetaEmitter() = default;

std::string MetaEmitter::backend_name(dombuild_backend_t backend) const {
    switch (backend) {
        case DOMBUILD_BACKEND_MAKE: return "make";
        case DOMBUILD_BACKEND_NINJA: return "ninja";
        case DOMBUILD_BACKEND_CMAKE: return "cmake";
        case DOMBUILD_BACKEND_MESON: return "meson";
        case DOMBUILD_BACKEND_BAZEL: return "bazel";
    }
    return "unknown";
}

bool MetaEmitter::emit(dombuild_backend_t backend, const std::string &output_dir) {
    std::error_code ec;
    std::filesystem::create_directories(output_dir, ec);
    if (ec) { diag_.error("DBLD-E010", "cannot create output directory: " + ec.message()); return false; }
    project_.materialize_targets();
    DependencyGraph graph;
    for (const auto &target : project_.targets()) graph.add_node(target);
    for (const auto &target : project_.targets()) {
        for (const auto &dep : target.dependencies) {
            if (!graph.find_node(dep)) { diag_.error("DBLD-E003", "unknown dependency: " + dep); return false; }
        }
        for (const auto &action : target.actions) {
            if (action.timeout > 0) { diag_.error("DBLD-E010", "backend export of action timeouts is unsupported"); return false; }
            for (const auto &arg : action.argv) {
                if (arg.find_first_of("\r\n") != std::string::npos) { diag_.error("DBLD-E010", "backend export of multiline arguments is unsupported"); return false; }
            }
        }
    }
    if (graph.has_cycle()) { diag_.error("DBLD-E003", "dependency cycle detected"); return false; }

    switch (backend) {
        case DOMBUILD_BACKEND_MAKE: return emit_make(output_dir);
        case DOMBUILD_BACKEND_NINJA: return emit_ninja(output_dir);
        case DOMBUILD_BACKEND_CMAKE: return emit_cmake(output_dir);
        case DOMBUILD_BACKEND_MESON: return emit_meson(output_dir);
        case DOMBUILD_BACKEND_BAZEL: return emit_bazel(output_dir);
    }

    diag_.error("DBLD-E010", "unknown backend");
    return false;
}

bool MetaEmitter::emit_make(const std::string &output_dir) {
    std::string content = generate_makefile(project_.targets());
    std::ofstream out(output_dir + "/Makefile");
    if (!out) {
        diag_.error("DBLD-E011", "cannot write Makefile to " + output_dir);
        return false;
    }
    out << content;
    return true;
}

bool MetaEmitter::emit_ninja(const std::string &output_dir) {
    std::string content = generate_ninja_build(project_.targets());
    std::ofstream out(output_dir + "/build.ninja");
    if (!out) {
        diag_.error("DBLD-E012", "cannot write build.ninja to " + output_dir);
        return false;
    }
    out << content;
    return true;
}

bool MetaEmitter::emit_cmake(const std::string &output_dir) {
    std::string content = generate_cmake_lists(project_.targets());
    std::ofstream out(output_dir + "/CMakeLists.txt");
    if (!out) {
        diag_.error("DBLD-E013", "cannot write CMakeLists.txt to " + output_dir);
        return false;
    }
    out << content;
    return true;
}

bool MetaEmitter::emit_meson(const std::string &output_dir) {
    std::string content = generate_meson_build(project_.targets());
    std::ofstream out(output_dir + "/meson.build");
    if (!out) {
        diag_.error("DBLD-E014", "cannot write meson.build to " + output_dir);
        return false;
    }
    out << content;
    return true;
}

bool MetaEmitter::emit_bazel(const std::string &output_dir) {
    std::string content = generate_bazel_build(project_.targets());
    std::ofstream out(output_dir + "/BUILD");
    if (!out) {
        diag_.error("DBLD-E015", "cannot write BUILD to " + output_dir);
        return false;
    }
    out << content;
    return true;
}

std::string MetaEmitter::generate_makefile(const std::vector<BuildTarget> &targets) const {
    std::ostringstream oss;
    oss << "# Generated by DOMBuild; requires GNU Make 4.3+\n.DEFAULT_GOAL := all\n.PHONY: all";
    for (const auto &t : targets) oss << " " << make_path(t.name);
    oss << "\nall:";
    if (project_.default_targets().empty()) for (const auto &t : targets) oss << " " << make_path(t.name);
    else for (const auto &name : project_.default_targets()) oss << " " << make_path(name);
    oss << "\n\n";
    for (const auto &t : targets) {
        StringList previous;
        for (size_t i = 0; i < t.actions.size(); ++i) {
            const auto &a = t.actions[i]; auto outputs = action_outputs(project_, t, i);
            if (a.outputs.empty()) oss << ".PHONY: " << make_path(outputs.front()) << "\n";
            for (const auto &path : outputs) oss << make_path(path) << " ";
            oss << (outputs.size() > 1 ? "&:" : ":");
            for (const auto &input : a.inputs) oss << " " << make_path(absolute_path(project_, input));
            oss << " |";
            for (const auto &dep : t.dependencies) oss << " " << make_path(dep);
            for (const auto &path : previous) oss << " " << make_path(path);
            oss << "\n\t" << replace_char(action_command(project_, a), '$', "$$") << "\n\n";
            if (!a.depfile.empty()) oss << "-include " << make_path(absolute_path(project_, a.depfile)) << "\n\n";
            previous = std::move(outputs);
        }
        oss << make_path(t.name) << ":";
        for (const auto &path : previous) oss << " " << make_path(path);
        for (const auto &dep : t.dependencies) oss << " " << make_path(dep);
        oss << "\n\n";
    }
    return oss.str();
}

std::string MetaEmitter::generate_ninja_build(const std::vector<BuildTarget> &targets) const {
    std::ostringstream oss;
    oss << "# Generated by DOMBuild — Ninja backend\n\nbuild __dombuild_always: phony\n\n";
    size_t index = 0;
    for (const auto &t : targets) {
        StringList previous;
        for (size_t i = 0; i < t.actions.size(); ++i) {
            const auto &a = t.actions[i]; auto outputs = action_outputs(project_, t, i);
            std::string rule = "action_" + std::to_string(index++);
            oss << "rule " << rule << "\n  command = " << replace_char(action_command(project_, a), '$', "$$") << "\n\n";
            if (!a.depfile.empty()) oss << "  depfile = " << ninja_path(absolute_path(project_, a.depfile)) << "\n\n";
            oss << "build";
            for (const auto &path : outputs) oss << " " << ninja_path(path);
            oss << ": " << rule;
            for (const auto &input : a.inputs) oss << " " << ninja_path(absolute_path(project_, input));
            if (a.outputs.empty()) oss << " __dombuild_always";
            oss << " ||";
            for (const auto &dep : t.dependencies) oss << " " << ninja_path(dep);
            for (const auto &path : previous) oss << " " << ninja_path(path);
            oss << "\n\n";
            previous = std::move(outputs);
        }
        oss << "build " << ninja_path(t.name) << ": phony";
        for (const auto &path : previous) oss << " " << ninja_path(path);
        for (const auto &dep : t.dependencies) oss << " " << ninja_path(dep);
        oss << "\n\n";
    }
    oss << "default";
    if (project_.default_targets().empty()) for (const auto &t : targets) oss << " " << ninja_path(t.name);
    else for (const auto &name : project_.default_targets()) oss << " " << ninja_path(name);
    oss << "\n";
    return oss.str();
}

std::string MetaEmitter::generate_cmake_lists(const std::vector<BuildTarget> &targets) const {
    std::ostringstream oss;
    oss << "# Generated by DOMBuild — explicit action graph\n"
        << "cmake_minimum_required(VERSION 3.20)\nproject(DOMBuildExport LANGUAGES NONE)\n\n";
    size_t index = 0;
    for (const auto &t : targets) {
        StringList previous;
        for (size_t i = 0; i < t.actions.size(); ++i) {
            const auto &a = t.actions[i]; StringList outputs;
            if (a.outputs.empty()) {
                std::string step = "__dombuild_step_" + std::to_string(index++);
                oss << "add_custom_target(" << step;
                outputs.push_back(step);
            } else {
                oss << "add_custom_command(OUTPUT";
                for (const auto &out : a.outputs) {
                    outputs.push_back(absolute_path(project_, out));
                    oss << " [==[" << outputs.back() << "]==]";
                }
            }
            oss << "\n  COMMAND /bin/sh -c [==[" << action_command(project_, a) << "]==]\n  DEPENDS";
            for (const auto &input : a.inputs) oss << " [==[" << absolute_path(project_, input) << "]==]";
            for (const auto &path : previous) oss << " [==[" << path << "]==]";
            for (const auto &dep : t.dependencies) oss << " [==[" << dep << "]==]";
            if (!a.depfile.empty()) oss << "\n  DEPFILE [==[" << absolute_path(project_, a.depfile) << "]==]";
            oss << "\n  VERBATIM)\n";
            previous = std::move(outputs);
        }
        bool is_default = project_.default_targets().empty() || std::find(project_.default_targets().begin(), project_.default_targets().end(), t.name) != project_.default_targets().end();
        oss << "add_custom_target(" << t.name << (is_default ? " ALL" : "") << " DEPENDS";
        for (const auto &path : previous) oss << " [==[" << path << "]==]";
        oss << ")\n\n";
    }
    for (const auto &t : targets) {
        if (t.dependencies.empty()) continue;
        oss << "add_dependencies(" << t.name;
        for (const auto &dep : t.dependencies) oss << " " << dep;
        oss << ")\n";
    }
    return oss.str();
}

std::string MetaEmitter::generate_meson_build(const std::vector<BuildTarget> &targets) const {
    std::ostringstream oss;
    oss << "# Generated by DOMBuild — Meson backend\n";
    oss << "project('" << project_.name() << "', 'c', 'cpp')\n\n";

    for (const auto &t : targets) {
        if (t.kind == DOMBUILD_KIND_EXECUTABLE) {
            oss << t.name << "_exe = executable('" << t.name << "', [";
            for (size_t i = 0; i < t.sources.size(); ++i) {
                if (i > 0) oss << ", ";
                oss << "'" << t.sources[i] << "'";
            }
            oss << "])\n";
        }
    }

    return oss.str();
}

std::string MetaEmitter::generate_bazel_build(const std::vector<BuildTarget> &targets) const {
    std::ostringstream oss;
    oss << "# Generated by DOMBuild — Bazel backend\n";
    oss << "load(\"@rules_cc//cc:defs.bzl\", \"cc_binary\", \"cc_library\")\n\n";

    for (const auto &t : targets) {
        switch (t.kind) {
            case DOMBUILD_KIND_EXECUTABLE:
                oss << "cc_binary(\n";
                oss << "    name = \"" << t.name << "\",\n";
                oss << "    srcs = [";
                for (size_t i = 0; i < t.sources.size(); ++i) {
                    if (i > 0) oss << ", ";
                    oss << "\"" << t.sources[i] << "\"";
                }
                oss << "],\n";
                if (!t.dependencies.empty()) {
                    oss << "    deps = [";
                    for (size_t i = 0; i < t.dependencies.size(); ++i) {
                        if (i > 0) oss << ", ";
                        oss << "\":" << t.dependencies[i] << "\"";
                    }
                    oss << "],\n";
                }
                oss << ")\n\n";
                break;
            case DOMBUILD_KIND_STATIC_LIBRARY:
                oss << "cc_library(\n";
                oss << "    name = \"" << t.name << "\",\n";
                oss << "    srcs = [";
                for (size_t i = 0; i < t.sources.size(); ++i) {
                    if (i > 0) oss << ", ";
                    oss << "\"" << t.sources[i] << "\"";
                }
                oss << "],\n";
                oss << ")\n\n";
                break;
            default:
                oss << "# custom: " << t.name << "\n";
                break;
        }
    }

    return oss.str();
}

} // namespace dombuild
