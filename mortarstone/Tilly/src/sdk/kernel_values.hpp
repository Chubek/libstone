#pragma once
// Session-local values crossing the compiler-generated KernIR frame ABI.
// Native execution is trusted: handles bound the helpers, not arbitrary C.
#include <ccamr/state.hpp>
#include <ccamr/vm.hpp>
#include <dynidl/bridge.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <span>

namespace tilly_kerncc {
using ccamr::Value;
using tourchstone::dynidl::Json;
using tourchstone::dynidl::Error;
using Bytes=std::vector<std::byte>;
class NativeValues {
    static constexpr std::size_t max_object=1024*1024, max_bytes=16*1024*1024, max_handles=4096;
    struct Object {
        Json type;
        Bytes bytes;
        void* pointer=nullptr;
        const void* owner=nullptr;
        bool is_pointer=false,buffer=false,read_only=false;
    };
    std::map<std::uintptr_t,std::unique_ptr<Object>> objects_;
    std::size_t total_=0;
    static std::size_t size(const Json& t) {
        std::size_t n=0;am8::kernir::get_unsigned_field(t,n,"size");
        if(!n||n>max_object)throw Error("kernel value size limit");
        return n;
    }
    static std::int64_t integer(const Value& v) {
        if(auto p=v.as_integer())return *p;
        throw Error("expected integer kernel argument");
    }
    static std::size_t length(const Value& v) {
        auto n=integer(v);
        if(n<0||std::uint64_t(n)>max_object)throw Error("kernel buffer length out of range");
        return static_cast<std::size_t>(n);
    }
    template<class T> static void store(std::span<std::byte> b,T n) {
        if(b.size()!=sizeof(T))throw Error("kernel ABI value width mismatch");
        std::memcpy(b.data(),&n,sizeof(T));
    }
    template<class T> static T load(std::span<const std::byte> b) {
        if(b.size()!=sizeof(T))throw Error("kernel ABI value width mismatch");
        T n{};std::memcpy(&n,b.data(),sizeof(T));return n;
    }
    template<class T> static void put_int(std::span<std::byte> b,std::int64_t n) {
        if constexpr(std::is_unsigned_v<T>) {
            if(n<0||static_cast<std::uint64_t>(n)>std::numeric_limits<T>::max())
                throw Error("kernel argument outside unsigned integer range");
        } else if(n<std::numeric_limits<T>::min()||n>std::numeric_limits<T>::max())
            throw Error("kernel argument outside signed integer range");
        store<T>(b,static_cast<T>(n));
    }
    template<class T> static Value get_int(std::span<const std::byte> b) {
        auto n=load<T>(b);
        if constexpr(std::is_unsigned_v<T>) {
            if(static_cast<std::uint64_t>(n)>INT64_MAX)throw Error("kernel result outside signed integer range");
        }
        return Value(static_cast<std::int64_t>(n));
    }
    Object& object(const Value& v) {
        auto h=v.as_light_userdata();
        if(!h)throw Error("expected kernel value handle");
        auto it=objects_.find(static_cast<std::uintptr_t>(*h));
        if(it==objects_.end())throw Error("invalid kernel value handle");
        return *it->second;
    }
    Value keep(std::unique_ptr<Object> o) {
        if(objects_.size()>=max_handles||o->bytes.size()>max_bytes-total_)
            throw Error("kernel session value budget exceeded");
        total_+=o->bytes.size();
        auto id=reinterpret_cast<std::uintptr_t>(o.get());objects_.emplace(id,std::move(o));
        return Value(static_cast<ccamr::LightUserdata>(id));
    }
    Value make_buffer(std::size_t n,const std::string* text=nullptr) {
        if(n>max_object)throw Error("kernel buffer size limit");
        auto o=std::make_unique<Object>();
        o->is_pointer=true;o->buffer=true;o->bytes.resize(n?n:1);
        if(text)std::memcpy(o->bytes.data(),text->data(),text->size());
        o->pointer=o->bytes.data();
        return keep(std::move(o));
    }
    Object& owned_buffer(const Value& v) {
        auto& o=object(v);
        if(!o.is_pointer||!o.buffer)throw Error("kernel memory operation requires an owned buffer");
        return o;
    }
    static std::string kind(const Json& t) {return t.at("kind").get<std::string>();}
    static bool is_record(const Json& t) {return kind(t)=="struct"||kind(t)=="union";}
    static const ccamr::Table& table(const Value& v) {
        auto* p=ccamr::table_of(v);
        if(!p)throw Error("expected kernel aggregate table or handle");
        return *p;
    }
    static std::span<const std::byte> sub(std::span<const std::byte> b,std::size_t off,std::size_t n) {
        if(off>b.size()||n>b.size()-off)throw Error("invalid kernel member range");
        return b.subspan(off,n);
    }
    static std::span<std::byte> sub(std::span<std::byte> b,std::size_t off,std::size_t n) {
        if(off>b.size()||n>b.size()-off)throw Error("invalid kernel member range");
        return b.subspan(off,n);
    }
    // Handles are deliberately not raw addresses. Foreign pointers can be
    // passed back into compatible native signatures; only owned buffers
    // are readable/writable by the managed memory helpers.
    void* pointer(const Value& v,const Json& t,const void* owner) {
        if(v.is_nil()||(v.as_integer()&&*v.as_integer()==0))return nullptr;
        if(auto s=v.as_string()) {
            if(!t.value("const_pointee",false)||t.value("pointee",std::string{})!="char ")
                throw Error("string requires const char* kernel argument");
            if(s->size()>=max_object)throw Error("kernel string length limit");
            return object(make_buffer(s->size()+1,s)).pointer;
        }
        auto& o=object(v);
        if(!o.is_pointer)throw Error("expected kernel pointer handle");
        if(o.buffer&&o.type.is_object()&&is_record(o.type)) {
            auto from=o.type.at("name").get<std::string>()+" "+o.type.at("tag").get<std::string>()+
                "#"+std::to_string(o.type.at("nominal_origin").get<std::uint64_t>());
            auto to=t.value("pointee",std::string{});
            if(to!="void "&&(from!=to||o.owner!=owner))
                throw Error("incompatible typed kernel buffer");
        }
        if(!o.buffer) {
            if(o.read_only&&!t.value("const_pointee",false))
                throw Error("cannot pass read-only kernel pointer as writable");
            auto from=o.type.value("pointee",std::string{}), to=t.value("pointee",std::string{});
            if(from!="void "&&to!="void "&&(from!=to||o.owner!=owner))
                throw Error("incompatible kernel pointer type");
        }
        return o.pointer;
    }
public:
    Value allocate(const Value& n) {auto count=length(n);if(!count)throw Error("empty kernel allocation");return make_buffer(count);}
    Value buffer(const Value& v) {
        auto s=v.as_string();if(!s||s->size()>=max_object)throw Error("expected bounded kernel buffer string");
        return make_buffer(s->size()+1,s); // trailing NUL for C strings
    }
    Value read(const Value& v,const Value& n) {
        auto& o=owned_buffer(v);auto count=length(n);
        if(o.type.is_object())throw Error("typed kernel buffers require Deref and Field");
        if(count>o.bytes.size())throw Error("kernel buffer read out of bounds");
        return Value(std::string(reinterpret_cast<const char*>(o.bytes.data()),count));
    }
    Value write(const Value& v,const Value& data) {
        auto& o=owned_buffer(v);auto s=data.as_string();
        if(o.type.is_object())throw Error("typed kernel buffers require native typed writes");
        if(!s||s->size()>o.bytes.size())throw Error("kernel buffer write out of bounds");
        std::memcpy(o.bytes.data(),s->data(),s->size());return v;
    }
    Value address(const Value& v) {
        auto& source=object(v);
        if(source.is_pointer)throw Error("kernel address requires a by-value aggregate");
        auto o=std::make_unique<Object>();
        o->is_pointer=true;o->buffer=true;o->type=source.type;
        o->owner=source.owner;o->bytes=source.bytes;o->pointer=o->bytes.data();
        return keep(std::move(o));
    }
    Value dereference(const Value& v) {
        auto& o=owned_buffer(v);
        if(!o.type.is_object())throw Error("kernel dereference requires a typed aggregate buffer");
        return unpack(o.type,o.bytes,o.owner);
    }
    Value object_size(const Value& v) {
        auto& o=object(v);
        if(o.is_pointer&&!o.buffer)throw Error("unknown borrowed pointer size");
        return Value(static_cast<std::int64_t>(o.bytes.size()));
    }
    Value field(const Value& v,const Value& key) {
        auto& o=object(v);
        if(o.is_pointer)throw Error("kernel field requires a by-value aggregate");
        if(kind(o.type)=="array") {
            auto i=integer(key);const auto& t=o.type.at("element");
            if(i<1||static_cast<std::uint64_t>(i)>o.type.at("extent").get<std::uint64_t>())
                throw Error("kernel array index out of bounds");
            return unpack(t,sub(std::span<const std::byte>(o.bytes),(i-1)*size(t),size(t)),o.owner);
        }
        auto k=key.as_string();if(!k||!is_record(o.type))throw Error("kernel field name required");
        for(const auto& f:o.type.at("fields"))if(f.at("name")==*k) {
            const auto& t=f.at("type");
            return unpack(t,sub(std::span<const std::byte>(o.bytes),f.at("offset"),size(t)),o.owner);
        }
        throw Error("unknown kernel aggregate field");
    }
    void pack(const Json& t,const Value& v,std::span<std::byte> b,const void* owner,unsigned depth=0) {
        if(depth>32||b.size()!=size(t))throw Error("invalid kernel value layout");
        const auto k=kind(t);
        if(k=="integer") {
            auto n=integer(v);if(t.value("boolean",false)&&(n!=0&&n!=1))throw Error("kernel boolean must be 0 or 1");
            bool u=t.value("unsigned",false)||t.value("boolean",false);
            switch(b.size()){
            case 1:if(u)put_int<std::uint8_t>(b,n);else put_int<std::int8_t>(b,n);return;
            case 2:if(u)put_int<std::uint16_t>(b,n);else put_int<std::int16_t>(b,n);return;
            case 4:if(u)put_int<std::uint32_t>(b,n);else put_int<std::int32_t>(b,n);return;
            case 8:if(u)put_int<std::uint64_t>(b,n);else put_int<std::int64_t>(b,n);return;
            default:throw Error("unsupported kernel integer width");
            }
        }
        if(k=="real") {
            double n;if(auto p=v.as_float())n=*p;else if(auto p=v.as_integer())n=static_cast<double>(*p);else throw Error("expected numeric kernel argument");
            auto name=t.at("name").get<std::string>();
            if(name=="float"){if(std::isfinite(n)&&std::abs(n)>std::numeric_limits<float>::max())throw Error("kernel float range exceeded");store<float>(b,static_cast<float>(n));}
            else if(name=="double")store<double>(b,n);
            else if(name=="long double")store<long double>(b,n);
            else throw Error("unsupported kernel real type");
            return;
        }
        if(k=="pointer") {store<void*>(b,pointer(v,t,owner));return;}
        if(v.as_light_userdata()){
            auto& o=object(v);
            if(o.is_pointer||o.owner!=owner||o.type!=t||o.bytes.size()!=b.size())
                throw Error("incompatible kernel aggregate handle");
            std::memcpy(b.data(),o.bytes.data(),b.size());return;
        }
        const auto& a=table(v);
        if(k=="array"){
            auto n=t.at("extent").get<std::size_t>();const auto& elem=t.at("element");
            if(a.raw_len()!=n)throw Error("kernel array length mismatch");
            Value key,next,item;std::size_t count=0;
            while(a.next(key,next,item)){auto i=next.as_integer();if(!i||*i<1||std::uint64_t(*i)>n)throw Error("kernel array must be dense");++count;key=next;}
            if(count!=n)throw Error("kernel array must be dense");
            for(std::size_t i=0;i<n;++i)pack(elem,a.raw_get_int(i+1),sub(b,i*size(elem),size(elem)),owner,depth+1);
            return;
        }
        if(is_record(t)){
            Value key,next,item;std::size_t count=0;
            while(a.next(key,next,item)){
                auto name=next.as_string();if(!name)throw Error("kernel record requires named fields");
                bool found=false;
                for(const auto& f:t.at("fields"))if(f.at("name")==*name){
                    const auto& ft=f.at("type");pack(ft,item,sub(b,f.at("offset"),size(ft)),owner,depth+1);found=true;break;}
                if(!found)throw Error("unknown kernel aggregate field");
                key=next;++count;
            }
            if(count!=(k=="union"?1:t.at("fields").size()))throw Error("kernel record field count mismatch");
            return;
        }
        throw Error("unsupported kernel object type");
    }
    Value unpack(const Json& t,std::span<const std::byte> b,const void* owner) {
        const auto k=kind(t);
        if(k=="void")return {};
        if(b.size()!=size(t))throw Error("invalid kernel result layout");
        if(k=="integer"){
            bool u=t.value("unsigned",false)||t.value("boolean",false);
            switch(b.size()){
            case 1: return u?get_int<std::uint8_t>(b):get_int<std::int8_t>(b);
            case 2: return u?get_int<std::uint16_t>(b):get_int<std::int16_t>(b);
            case 4: return u?get_int<std::uint32_t>(b):get_int<std::int32_t>(b);
            case 8: return u?get_int<std::uint64_t>(b):get_int<std::int64_t>(b);
            default:throw Error("unsupported kernel integer width");
            }
        }
        if(k=="real"){
            auto name=t.at("name").get<std::string>();
            if(name=="float")return Value(static_cast<double>(load<float>(b)));
            if(name=="double")return Value(load<double>(b));
            if(name=="long double"){
                auto n=load<long double>(b);auto d=static_cast<double>(n);
                if(std::isfinite(n)&&(!std::isfinite(d)||static_cast<long double>(d)!=n))
                    throw Error("kernel long double result not exactly representable");
                return Value(d);
            }
            throw Error("unsupported kernel real result");
        }
        if(k=="pointer"){
            auto p=load<void*>(b);if(!p)return Value(std::int64_t(0));
            // Preserve buffer identity only for the exact start address.
            // A const result is never widened into a writable managed view.
            if(!t.value("const_pointee",false))
                for(auto& [id,o]:objects_)if(o->buffer&&o->pointer==p)
                    return Value(static_cast<ccamr::LightUserdata>(id));
            auto o=std::make_unique<Object>();o->is_pointer=true;o->type=t;o->pointer=p;
            o->owner=owner;o->read_only=t.value("const_pointee",false);return keep(std::move(o));
        }
        if(is_record(t)||k=="array"){
            auto o=std::make_unique<Object>();o->type=t;o->owner=owner;o->bytes.assign(b.begin(),b.end());
            return keep(std::move(o));
        }
        throw Error("unsupported kernel result object");
    }
};
}
