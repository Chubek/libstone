#pragma once
#include "descriptor.hpp"
namespace archbfo {
struct Entity {
    Role role=Role::none;std::string table;
    U row=0,parent=UINT64_MAX,source_offset=0;
    std::map<std::string,U,std::less<>> integers;
    std::map<std::string,std::string,std::less<>> strings;
    U get(std::string_view key,U fallback=0)const{auto i=integers.find(key);return i==integers.end()?fallback:i->second;}
    std::string_view text(std::string_view key)const{auto i=strings.find(key);return i==strings.end()?std::string_view{}:i->second;}
};
struct Object {
    std::shared_ptr<const Descriptor> format;
    std::shared_ptr<const Bytes> native;
    std::map<std::string,U,std::less<>> metadata;
    std::map<std::string,std::vector<Row>,std::less<>> tables;
    std::vector<Entity> entities;
    std::vector<const Entity*> select(Role r)const{
        std::vector<const Entity*> out;for(auto& x:entities)if(x.role==r)out.push_back(&x);return out;
    }
    const Entity& section(std::string_view name)const{
        const Entity* found=nullptr;
        for(auto& x:entities)if(x.role==Role::section&&x.text("name")==name){require(!found,"ambiguous section name");found=&x;}
        require(found,"section absent");return *found;
    }
    Bytes decoded_contents(const Entity& e)const{
        auto raw=contents(e);if(e.get("encoding")==0)return Bytes(raw.begin(),raw.end());
        require(e.get("encoding")==1&&!(raw.size()&1),"unknown payload encoding");
        Bytes result;result.reserve(raw.size()/2);for(U i=0;i<raw.size();i+=2)result.push_back(static_cast<uint8_t>(hex_number(raw,i,2)));return result;
    }
    View contents(const Entity& e)const{
        auto size=e.get("file_size",e.get("size"));
        return size?slice(*native,e.get("offset"),size):View{};
    }
};
}
