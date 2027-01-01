#pragma once
// Checked, compiler-generated frame adapters. Object representations are
// marshalled by the caller; the C compiler implements the real call ABI.
#include <dynidl/krnidl.hpp>
#include <span>
namespace tourchstone::dynidl {
inline bool bridgeable(const Json& fn) {
    if(!fn.value("definition",false)||fn.value("variadic",true)||
       fn.value("call_abi",std::string{})!="c-default")return false;
    const auto& params=fn.at("parameters");
    if(!params.is_array()||params.size()>8)return false;
    const auto& result=fn.at("return_type");
    if(!result.contains("abi"))return false;
    for(const auto& p:params)if(!p.at("type").contains("abi"))return false;
    return true;
}
class BridgeFunction {
    using Call=void(*)(void*,const void* const*);
    Handle handle_;
    Json signature_;
    Call call_=nullptr;
public:
    BridgeFunction(const Library& lib, const Json& expected)
        : handle_(lib.handle_),signature_(expected) {
        auto name=expected.at("name").get<std::string>();
        const auto& f=lib.interface().function(name);
        if(f!=expected||!bridgeable(f))throw Error("KrnIDL bridge signature changed: "+name);
        const auto symbol="krn_bridge_"+name;
        tdyn_symbol_info_t info{};
        check(tdyn_library_find_symbol_info(handle_.get(),symbol.c_str(),TDYN_SYMBOL_TABLE_DYNAMIC,&info));
        if(info.undefined||info.hidden||!info.exported||info.kind!=TDYN_SYMBOL_FUNCTION)
            throw Error("KrnIDL bridge symbol is not a defined dynamic function");
        void* raw=nullptr;check(tdyn_library_symbol(handle_.get(),symbol.c_str(),&raw));
        if(!raw)throw Error("null KrnIDL bridge address");
        call_=reinterpret_cast<Call>(raw);
    }
    const Json& signature() const noexcept {return signature_;}
    void operator()(std::span<std::byte> result,std::span<const std::span<const std::byte>> args) const {
        const auto& params=signature_.at("parameters");
        const auto& ret=signature_.at("return_type").at("abi");
        if(args.size()!=params.size()||result.size()!=ret.value("size",std::size_t(0)))
            throw Error("KrnIDL bridge frame shape mismatch");
        std::vector<const void*> pointers;
        for(std::size_t i=0;i<args.size();++i) {
            if(args[i].size()!=params.at(i).at("type").at("abi").at("size"))
                throw Error("KrnIDL bridge argument size mismatch");
            pointers.push_back(args[i].data());
        }
        call_(result.empty()?nullptr:result.data(),pointers.data());
    }
};
}
