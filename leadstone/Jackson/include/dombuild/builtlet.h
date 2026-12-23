#ifndef DOMBUILD_BUILDLET_H
#define DOMBUILD_BUILDLET_H

#include "dombuild/types.h"
#include <string>
#include <vector>

namespace dombuild {

class Buildlet {
public:
    explicit Buildlet(const std::string &name);
    ~Buildlet();

    const std::string &name() const { return name_; }
    void set_name(const std::string &name) { name_ = name; }
    void set_dependencies(const StringList &deps) { dependencies_ = deps; }

    void set_kind(dombuild_buildlet_kind_t kind) { kind_ = kind; }
    dombuild_buildlet_kind_t kind() const { return kind_; }

    void set_language(const std::string &lang) { language_ = lang; }
    const std::string &language() const { return language_; }

    void set_languages(const StringList &langs) { languages_ = langs; }
    const StringList &languages() const { return languages_; }

    void add_source(const std::string &source) { sources_.push_back(source); }
    const StringList &sources() const { return sources_; }
    int source_count() const { return static_cast<int>(sources_.size()); }

    void add_header(const std::string &header) { headers_.push_back(header); }
    const StringList &headers() const { return headers_; }

    void add_dependency(const std::string &dep) { dependencies_.push_back(dep); }
    const StringList &dependencies() const { return dependencies_; }
    int dep_count() const { return static_cast<int>(dependencies_.size()); }

    void add_public_include_dir(const std::string &dir) { public_include_dirs_.push_back(dir); }
    const StringList &public_include_dirs() const { return public_include_dirs_; }

    void add_private_include_dir(const std::string &dir) { private_include_dirs_.push_back(dir); }
    const StringList &private_include_dirs() const { return private_include_dirs_; }

    void add_define(const std::string &def) { defines_.push_back(def); }
    const StringList &defines() const { return defines_; }
    void set_compile_options(const StringList &v) { compile_options_ = v; }
    void set_link_options(const StringList &v) { link_options_ = v; }

    void add_output(const std::string &output) { outputs_.push_back(output); }
    const StringList &outputs() const { return outputs_; }

    void add_action(const BuildAction &action) { actions_.push_back(action); }
    const std::vector<BuildAction> &actions() const { return actions_; }

    void set_metadata(const std::string &key, const std::string &value);
    const StringMap &metadata() const { return metadata_; }

    void set_location(const SourceLocation &loc) { location_ = loc; }
    const SourceLocation &location() const { return location_; }

    BuildTarget to_target() const;

private:
    std::string name_;
    dombuild_buildlet_kind_t kind_ = DOMBUILD_KIND_CUSTOM;
    std::string language_;
    StringList languages_;
    StringList sources_;
    StringList headers_;
    StringList dependencies_;
    StringList public_include_dirs_;
    StringList private_include_dirs_;
    StringList defines_;
    StringList compile_options_;
    StringList link_options_;
    StringList outputs_;
    std::vector<BuildAction> actions_;
    StringMap metadata_;
    SourceLocation location_;
};

} // namespace dombuild

#endif // DOMBUILD_BUILDLET_H
