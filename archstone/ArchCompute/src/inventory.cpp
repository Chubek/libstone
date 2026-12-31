#include <archcompute/compute.hpp>
#include <filesystem>
#include <fstream>
namespace archcompute {
std::vector<Resource> inventory(){
    std::vector<Resource> out;
#ifdef __linux__
    namespace fs=std::filesystem;
    for(auto bus:{"pci","usb"}){
        std::error_code e;auto p=fs::path("/sys/bus")/bus/"devices";
        for(fs::directory_iterator i(p,e),end;!e&&i!=end;i.increment(e)){
            if(out.size()>=2048)return out;
            auto path=i->path();auto read=[&](const char* name){std::ifstream f(path/name);std::string s;if(f)std::getline(f,s);if(s.size()>64)s.resize(64);return s;};
            auto vendor=read(std::string_view(bus)=="pci"?"vendor":"idVendor"),device=read(std::string_view(bus)=="pci"?"device":"idProduct");
            if(vendor.empty()||device.empty())continue;
            Resource r;r.id=std::string(bus)+":"+path.filename().string();r.domain=r.id;
            r.label=vendor+":"+device;r.kind=AC_OTHER;r.access=AC_NATIVE;
            if(std::string_view(bus)=="pci"){auto cls=read("class");if(cls.starts_with("0x03"))r.kind=AC_GPU;}
            // Inventory is explicitly NOT a provider. No unsupported capability
            // claim, MMIO, reset, binding, firmware or device access occurs.
            r.type_mask=r.op_mask=r.memory_bytes=r.max_words=0;out.push_back(std::move(r));
        }
    }
#endif
    return out;
}
}
