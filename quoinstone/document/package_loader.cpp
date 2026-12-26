#include <quoinstone/document.hpp>
#include "../packages/manifest.hpp"
#include <algorithm>
#include <stdexcept>

namespace quoinstone::document {
void Compiler::register_manifest_package(std::string_view text,Package loader,bool approved) {
    if(!loader)throw std::invalid_argument("empty package loader");
    auto manifest=packages::parse_manifest(text);
    PackageKey key{manifest.id.name,manifest.id.version};
    if(packages_.count(key.first)||manifest_packages_.count(key))
        throw std::invalid_argument("duplicate package identity "+key.first+"@"+key.second);
    if(manifest_packages_.size()>=256)throw std::length_error("manifest package limit exceeded");
    manifest_packages_.emplace(std::move(key),ManifestPackage{std::string(text),std::move(loader),approved});
}
void Compiler::approve_manifest_package(std::string name,std::string version,bool approved) {
    auto it=manifest_packages_.find({name,version});
    if(it==manifest_packages_.end())throw std::invalid_argument("unknown manifest package");
    it->second.approved=approved;
}
void Compiler::select_package_version(std::string name,std::string version) {
    if(!manifest_packages_.count({name,version}))throw std::invalid_argument("unknown manifest package");
    selected_packages_.insert_or_assign(std::move(name),std::move(version));
}
void Compiler::load_packages(const std::vector<std::string>& requested,std::set<std::string>& loaded) {
    std::vector<packages::Manifest> catalog;
    std::set<packages::Id> approved;
    std::vector<packages::Id> roots;
    std::vector<std::string> legacy;
    for(const auto& [key,entry]:manifest_packages_){
        catalog.push_back(packages::parse_manifest(entry.manifest));
        if(entry.approved)approved.insert({key.first,key.second});
    }
    for(const auto& name:requested){
        auto pin=selected_packages_.find(name);
        if(pin!=selected_packages_.end()){
            roots.push_back({name,pin->second});
            continue;
        }
        auto first=manifest_packages_.lower_bound({name,{}});
        if(first!=manifest_packages_.end()&&first->first.first==name)
            throw std::runtime_error("package version not selected: "+name);
        if(!packages_.count(name))throw std::runtime_error("unknown package "+name);
        legacy.push_back(name);
    }
    // Resolve the complete manifest set before invoking any callback.
    auto ordered=packages::resolve(catalog,roots,approved);
    for(const auto& id:ordered){
        auto pin=selected_packages_.find(id.name);
        if(pin!=selected_packages_.end()&&pin->second!=id.version)
            throw std::runtime_error("dependency conflicts with selected version: "+id.name);
        if(packages_.count(id.name))throw std::runtime_error("legacy package conflicts with manifest: "+id.name);
    }
    // Freeze the callback plan: a loader may define commands and environments
    // but cannot retroactively replace an already approved dependency.
    std::vector<std::pair<std::string,Package>> plan;
    for(const auto& id:ordered)plan.emplace_back(id.name+"@"+id.version,manifest_packages_.at({id.name,id.version}).loader);
    for(const auto& name:legacy)plan.emplace_back(name,packages_.at(name));
    for(auto& [label,loader]:plan)if(loaded.insert(label).second)loader(*this);
}
void Compiler::link_manifest_dependencies(Document& document) const {
    std::map<std::string,firestone::ir::NodeId> nodes;
    for(auto id:document.dependencies.nodes())nodes.emplace(document.dependencies.node(id),id);
    for(const auto& [key,entry]:manifest_packages_){
        auto parent=nodes.find("package:"+key.first+"@"+key.second);
        if(parent==nodes.end())continue;
        for(const auto& dep:packages::parse_manifest(entry.manifest).dependencies){
            auto child=nodes.find("package:"+dep.name+"@"+dep.version);
            if(child!=nodes.end())document.dependencies.add_edge(parent->second,child->second);
        }
    }
}

}
