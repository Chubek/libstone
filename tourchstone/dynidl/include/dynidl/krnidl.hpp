#pragma once
#include <kernir/model.hpp>
#include <dynload.h>
#include <filesystem>
#include <memory>
#include <set>
#include <functional>
#include <climits>
#include <type_traits>
#include <utility>
namespace tourchstone::dynidl {
using am8::kernir::Json; using am8::kernir::Error;
inline void check(tdyn_status_t rc) {
    if(rc!=TDYN_OK)throw Error(std::string("DynLOAD: ")+tdyn_last_error());
}
using Handle=std::shared_ptr<tdyn_library_t>;
inline Handle open(const std::filesystem::path& path,unsigned flags) {
    tdyn_library_t* raw=nullptr;check(tdyn_library_open(path.string().c_str(),flags,&raw));
    return Handle(raw,tdyn_library_close);
}
class Interface {
    Json data_;
public:
    explicit Interface(std::string_view bytes) {
        try {
            if(bytes.size()>16u*1024u*1024u)throw Error("KrnIDL size limit");
            data_=Json::parse(bytes.begin(),bytes.end(),[](int depth,Json::parse_event_t,Json&){
                if(depth>32)throw Error("KrnIDL nesting limit");
                return true;});
            if(data_.at("format")!="KrnIDL/1"||!data_.at("functions").is_array()||
                !data_.at("target").is_object()||!data_.at("portable").is_object())
                throw Error("invalid KrnIDL document");
            auto digest=data_.at("interface_sha256").get<std::string>();
            auto copy=data_;copy.erase("interface_sha256");
            if(am8::kernir::sha256(copy.dump())!=digest)throw Error("KrnIDL digest mismatch");
            std::set<std::string> names,symbols;
            for(const auto& f:data_.at("functions")) {
                auto n=f.at("name").get<std::string>(),s=f.at("symbol").get<std::string>();
                if(!am8::kernir::identifier(n)||!am8::kernir::identifier(s)||
                   !names.insert(n).second||!symbols.insert(s).second||
                   !f.at("definition").get<bool>()||f.at("variadic").get<bool>()||
                   !f.at("parameters").is_array())
                    throw Error("invalid KrnIDL callable");
            }
        } catch(const Json::exception& e){throw Error(std::string("KrnIDL failure: ")+e.what());}
    }
    const Json& data() const noexcept {return data_;}
    const Json& function(std::string_view name) const {
        for(const auto& f:data_.at("functions"))if(f.at("name")==name)return f;
        throw Error("KrnIDL function not found");
    }
    void check_host() const {
        const auto& t=data_.at("target");
        if(t.at("char_bits")!=CHAR_BIT||t.at("short_bits")!=sizeof(short)*CHAR_BIT||
           t.at("int_bits")!=sizeof(int)*CHAR_BIT||t.at("long_bits")!=sizeof(long)*CHAR_BIT||
           t.at("long_long_bits")!=sizeof(long long)*CHAR_BIT||
           t.at("pointer_bits")!=sizeof(void*)*CHAR_BIT||
           t.at("char_signed")!=std::is_signed_v<char>||
           t.at("int_alignment")!=alignof(int)||t.at("pointer_alignment")!=alignof(void*)||
           t.at("float_alignment")!=alignof(float)||t.at("double_alignment")!=alignof(double))
            throw Error("KrnIDL target does not match host ABI");
    }
    void check_exports(const Handle& handle) const {
        for(const auto& f:data_.at("functions")) {
            tdyn_symbol_info_t info{};
            check(tdyn_library_find_symbol_info(handle.get(),f.at("symbol").get<std::string>().c_str(),
                                               TDYN_SYMBOL_TABLE_DYNAMIC,&info));
            if(info.undefined||info.hidden||!info.exported||info.kind!=TDYN_SYMBOL_FUNCTION)
                throw Error("KrnIDL symbol is not a defined dynamic function");
        }
    }
};
inline Interface read(const Handle& handle) {
    const void* p=nullptr;std::size_t n=0;check(tdyn_library_krnidl(handle.get(),&p,&n));
    return Interface(std::string_view(static_cast<const char*>(p),n));
}
inline Interface inspect(const std::filesystem::path& path) {
    auto h=open(path,TDYN_OPEN_INSPECT_ONLY);
    auto i=read(h);i.check_exports(h);return i;
}
template<class T> inline bool scalar(const Json& type) {
    if(!type.is_object()||type.value("pointers",1u)||type.value("has_extent",false))return false;
    auto s=type.value("spelling",std::string{});
    if constexpr(std::is_same_v<T,void>)return s=="void";
    else if constexpr(std::is_same_v<T,int>)return s=="int";
    else if constexpr(std::is_same_v<T,unsigned int>)return s=="unsigned int";
    else if constexpr(std::is_same_v<T,long>)return s=="long"||s=="long int";
    else if constexpr(std::is_same_v<T,unsigned long>)return s=="unsigned long"||s=="unsigned long int";
    else if constexpr(std::is_same_v<T,long long>)return s=="long long"||s=="long long int";
    else if constexpr(std::is_same_v<T,unsigned long long>)return s=="unsigned long long"||s=="unsigned long long int";
    // KrnIDL/1 records alignment but not floating representation or width.
    // Do not invoke through an ABI whose compatibility cannot be established.
    else if constexpr(std::is_same_v<T,float>||std::is_same_v<T,double>)return false;
    else if constexpr(std::is_same_v<T,bool>)return s=="_Bool"||s=="bool";
    else return false;
}
class IntegerFunction;
class Library {
    friend class IntegerFunction;
    friend class BridgeFunction;
    Handle handle_;Interface interface_;
    Library(Handle h,Interface i):handle_(std::move(h)),interface_(std::move(i)){}
public:
    static Library load(const std::filesystem::path& path,bool trusted) {
        if(!trusted)throw Error("native execution requires explicit trust; inspection is not execution approval");
        auto before=open(path,TDYN_OPEN_INSPECT_ONLY);
        auto iface=read(before);iface.check_host();iface.check_exports(before);
        if(tdyn_library_native_compatibility(before.get())!=TDYN_NATIVE_COMPAT_COMPATIBLE)
            throw Error("object is not compatible with this host");
        // Native constructors can execute; only trusted, stable paths qualify.
        auto h=open(path,TDYN_OPEN_NOW|TDYN_OPEN_LOCAL|TDYN_OPEN_REQUIRE_INSPECT);
        auto after=read(h);after.check_host();after.check_exports(h);
        if(after.data()!=iface.data())throw Error("library metadata changed between inspection and load");
        return Library(std::move(h),std::move(iface));
    }
    const Interface& interface() const noexcept {return interface_;}
    template<class R,class... A> std::function<R(A...)> function(std::string_view name) const {
        const auto& m=interface_.function(name);const auto& args=m.at("parameters");
        if(m.value("call_abi",std::string{})!="c-default"||!scalar<R>(m.at("return_type"))||args.size()!=sizeof...(A))
            throw Error("KrnIDL return type or arity mismatch");
        std::size_t i=0;
        if(!((scalar<A>(args.at(i++).at("type")))&&...))throw Error("KrnIDL argument type mismatch");
        void* raw=nullptr;
        check(tdyn_library_symbol(handle_.get(),m.at("symbol").get<std::string>().c_str(),&raw));
        auto f=reinterpret_cast<R(*)(A...)>(raw);
        return [h=handle_,f](A... args) -> R {return f(std::forward<A>(args)...);};
    }
};
} // namespace tourchstone::dynidl
