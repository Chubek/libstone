#include <edir/profile.hpp>
#include <algorithm>
#include <set>
#include <type_traits>
#include <utility>
namespace edir {
namespace {
[[noreturn]] void reject(const std::string& msg) {
    throw std::invalid_argument("profile overlay: "+msg);
}
void checked(const Profile& p) {
    auto report=validate(p);
    if(!report.ok()) {
        for(const auto& d:report.diagnostics)
            if(d.severity==Diagnostic::Severity::error)
                reject("invalid profile '"+p.name+"': "+d.code+" ["+d.subject+"]: "+d.message);
        reject("invalid profile '"+p.name+"'");
    }
}
// KeyOf for records and RemoveKey for removal specifications may be
// distinct. Both return owning comparable keys.
template<class Record,class Removal,class KeyOf,class RemoveKey>
void edit(std::vector<Record>& dst,const std::vector<Record>& adds,
          const std::vector<Record>& replacements,const std::vector<Removal>& removals,
          KeyOf key,RemoveKey rkey,std::string_view label) {
    using Key=std::decay_t<decltype(key(std::declval<const Record&>()))>;
    std::map<Key,std::size_t> original;
    for(std::size_t i=0;i<dst.size();++i)
        if(!original.emplace(key(dst[i]),i).second)reject(std::string(label)+" base has duplicate identity");
    std::set<Key> changed, deleted;
    for(const auto& r:removals) {
        auto k=rkey(r);
        if(!changed.insert(k).second)reject(std::string(label)+" has conflicting overlay edits");
        if(!original.contains(k))reject(std::string(label)+" removal does not exist in base");
        deleted.insert(std::move(k));
    }
    for(const auto& r:replacements) {
        auto k=key(r);
        if(!changed.insert(k).second)reject(std::string(label)+" has conflicting overlay edits");
        auto i=original.find(k);
        if(i==original.end())reject(std::string(label)+" replacement does not exist in base");
        dst[i->second]=r;
    }
    for(const auto& r:adds) {
        auto k=key(r);
        if(!changed.insert(k).second)reject(std::string(label)+" has conflicting overlay edits");
        if(original.contains(k))reject(std::string(label)+" addition already exists in base");
    }
    std::erase_if(dst,[&](const auto& r){return deleted.contains(key(r));});
    dst.insert(dst.end(),adds.begin(),adds.end());
}
}
Profile derive_profile(const Profile& base,const ProfileOverlay& patch) {
    checked(base);
    if(patch.version!=schema_version)reject("unsupported schema version");
    if(patch.name.empty() || patch.name==base.name)reject("derived profile requires a distinct name");
    Profile result=base;
    result.name=patch.name;
    if(patch.max_bytes)result.max_bytes=*patch.max_bytes;
    if(patch.default_mode)result.default_mode=*patch.default_mode;
    if(patch.default_features)result.default_features=*patch.default_features;
    if(patch.length_rules)result.length_rules=*patch.length_rules;
    auto str=[](const std::string& r){return r;};
    edit(result.modes,patch.add_modes,{},patch.remove_modes,str,str,"mode");
    edit(result.features,patch.add_features,patch.replace_features,patch.remove_features,
         [](const Feature& f){return f.name;},str,"feature");
    edit(result.registers,patch.add_registers,patch.replace_registers,patch.remove_registers,
         [](const Register& r){return std::pair{r.bank,r.name};},
         [](const RegisterKey& r){return std::pair{r.bank,r.name};},"register");
    edit(result.forms,patch.add_forms,patch.replace_forms,patch.remove_forms,
         [](const Form& f){return f.id;},str,"form");
    checked(result);
    return result;
}
void ProfileRegistry::add(Profile p) {
    checked(p);
    auto name=p.name;
    if(!profiles_.emplace(std::move(name),std::move(p)).second)
        reject("profile already registered");
}
void ProfileRegistry::add_derived(std::string_view base,const ProfileOverlay& patch) {
    add(derive_profile(at(base),patch));
}
const Profile& ProfileRegistry::at(std::string_view name) const {
    auto i=profiles_.find(name);
    if(i==profiles_.end())throw std::out_of_range("unknown profile: "+std::string(name));
    return i->second;
}
bool ProfileRegistry::contains(std::string_view name) const noexcept {return profiles_.contains(name);}
std::vector<std::string> ProfileRegistry::names() const {
    std::vector<std::string> result;
    result.reserve(profiles_.size());
    for(const auto& [name,_]:profiles_)result.push_back(name);
    return result;
}
} // namespace edir
