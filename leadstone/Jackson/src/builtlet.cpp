#include "dombuild/buildlet.h"

namespace dombuild {

Buildlet::Buildlet(const std::string &name) : name_(name) {}

Buildlet::~Buildlet() = default;

void Buildlet::set_metadata(const std::string &key, const std::string &value) {
    metadata_[key] = value;
}

BuildTarget Buildlet::to_target() const {
    BuildTarget t;
    t.name = name_;
    t.kind = kind_;
    t.language = language_;
    t.languages = languages_;
    t.sources = sources_;
    t.headers = headers_;
    t.dependencies = dependencies_;
    t.public_include_dirs = public_include_dirs_;
    t.private_include_dirs = private_include_dirs_;
    t.defines = defines_;
    t.compile_options = compile_options_;
    t.link_options = link_options_;
    t.outputs = outputs_;
    t.actions = actions_;
    t.metadata = metadata_;
    t.location = location_;
    return t;
}

} // namespace dombuild
