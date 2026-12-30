#pragma once
#include <archbfo/archbfo.hpp>
namespace tourchstone::dynload {
// Inspect independently of qBFD and independently of native loading.
// The returned object owns the immutable input snapshot.
class DescriptorInspection {
    archbfo::Object object_;
public:
    explicit DescriptorInspection(archbfo::Object object):object_(std::move(object)){}
    static DescriptorInspection open(const archbfo::Registry& formats,const std::filesystem::path& path){
        return DescriptorInspection(formats.open(archbfo::load_file(path)));
    }
    const archbfo::Object& object()const noexcept{return object_;}
    archbfo::View section(std::string_view name)const{return object_.contents(object_.section(name));}
    archbfo::View interface_bytes()const{
        auto name=object_.format->name;
        if(name.starts_with("pe"))return section(".krnidl");
        if(name.starts_with("macho"))return section("__interface");
        return section(".interface");
    }
};
}
