#ifndef DOMBUILD_TYPES_H
#define DOMBUILD_TYPES_H

#include "dombuild.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>

namespace dombuild {

using StringList = std::vector<std::string>;
using StringMap = std::unordered_map<std::string, std::string>;

struct SourceLocation {
    std::string file;
    int line = 0;
    int column = 0;
};

struct BuildAction {
    std::string kind;
    std::string command;
    StringList argv;
    std::string cwd;
    StringMap env;
    StringList inputs;
    StringList outputs;
    std::string depfile;
    double timeout = 0.0;
    int priority = 0;

    std::string fingerprint() const;
};

struct BuildTarget {
    std::string name;
    dombuild_buildlet_kind_t kind = DOMBUILD_KIND_CUSTOM;
    std::string language;
    StringList languages;
    StringList sources;
    StringList headers;
    StringList dependencies;
    StringList public_include_dirs;
    StringList private_include_dirs;
    StringList defines;
    StringList compile_options;
    StringList link_options;
    StringList outputs;
    StringMap metadata;
    std::vector<BuildAction> actions;
    SourceLocation location;
    bool is_default = false;
};

struct HermeticPolicy {
    std::string environment = "clean";
    std::string network = "disabled";
    std::string undeclared_reads = "error";
    std::string undeclared_writes = "error";
    std::string timestamps = "normalized";
};

struct ToolchainEntry {
    std::string name;
    std::string path;
    std::string version;
    StringMap metadata;
};

struct Toolchain {
    std::string name;
    std::vector<ToolchainEntry> entries;
};

struct ProjectOptions {
    std::string name;
    std::string overarching_language;
    dombuild_mode_t mode = DOMBUILD_MODE_DIRECT;
    dombuild_backend_t meta_backend = DOMBUILD_BACKEND_NINJA;
    StringList default_targets;
    StringMap variables;
    SourceLocation location;
};

} // namespace dombuild

#endif // DOMBUILD_TYPES_H
