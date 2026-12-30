#pragma once
#include "archbfo.hpp"
namespace archbfo::compat {
class File {
    Object object_;
public:
    explicit File(Object object):object_(std::move(object)){}
    static File open(const Registry& r,const std::filesystem::path& path){return File(r.open(load_file(path)));}
    std::vector<const Entity*> sections()const{return object_.select(Role::section);}
    std::vector<const Entity*> symbols()const{return object_.select(Role::symbol);}
    std::vector<const Entity*> relocs()const{return object_.select(Role::relocation);}
    View section_bytes(std::string_view name)const{return object_.contents(object_.section(name));}
    const Object& object()const{return object_;}
};
}
