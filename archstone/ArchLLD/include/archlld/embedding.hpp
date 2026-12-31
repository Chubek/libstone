#pragma once
#include <archlld/embedding.h>
#include <functional>
#include <exception>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace archlld::embed {
class Error: public std::runtime_error {using std::runtime_error::runtime_error;};
using Context=std::shared_ptr<archlld_context>;
inline void checked(const Context& c,int code){if(code)throw Error(archlld_error(c.get()));}
inline std::string owned(std::string_view s){if(s.find('\0')!=s.npos)throw Error("embedded NUL in API name");return std::string(s);}
template<class T,void(*Free)(T*)> using Handle=std::unique_ptr<T,decltype(Free)>;
class Result {
    Handle<archlld_result,archlld_result_free> result_{nullptr,archlld_result_free};
public:
    explicit Result(archlld_result* r):result_(r,archlld_result_free){if(!r)throw Error("empty result");}
    std::span<const uint8_t> bytes()const{size_t n=0;auto p=archlld_result_bytes(result_.get(),&n);return {p,n};}
    std::span<const uint8_t> gbin()const{size_t n=0;auto p=archlld_result_gbin(result_.get(),&n);return {p,n};}
    std::string_view report()const{return archlld_result_report(result_.get());}
    std::string_view proofs()const{return archlld_result_proofs(result_.get());}
    std::string_view dot()const{return archlld_result_dot(result_.get());}
};
using Resolver=std::function<std::optional<uint64_t>(std::string_view,std::string_view)>;
class MemoryProvider {
public:
    virtual ~MemoryProvider()=default;
    virtual void begin(const archlld_image_info&)=0;
    virtual void reserve(uint64_t,uint64_t)=0;
    virtual void write(uint64_t,std::span<const uint8_t>)=0;
    virtual void zero(uint64_t,uint64_t)=0;
    virtual void protect(uint64_t,uint64_t,uint32_t)=0;
    virtual void commit()=0;
    virtual void abort() noexcept=0;
};
class AddressSpace;
class Plan;
class PreparedImage {
    Context context_;
    Handle<archlld_prepared_image,archlld_prepared_image_free> image_{nullptr,archlld_prepared_image_free};
    friend class AddressSpace;
public:
    PreparedImage(Context context,archlld_prepared_image* p):context_(std::move(context)),image_(p,archlld_prepared_image_free){if(!p)throw Error("empty prepared image");}
    archlld_image_info info()const{archlld_image_info i{};if(archlld_prepared_image_info(image_.get(),&i))throw Error("closed image");return i;}
    archlld_region_view region(size_t n)const{archlld_region_view r{};if(archlld_prepared_image_region(image_.get(),n,&r))throw Error("region out of range");return r;}
    std::string_view dependency(size_t n)const{auto p=archlld_prepared_image_import(image_.get(),n);if(!p)throw Error("import out of range");return p;}
    archlld_binding_view binding(size_t n)const{archlld_binding_view b{};if(archlld_prepared_image_binding(image_.get(),n,&b))throw Error("binding out of range");return b;}
    archlld_export_view export_at(size_t n)const{archlld_export_view e{};if(archlld_prepared_image_export(image_.get(),n,&e))throw Error("export out of range");return e;}
    std::optional<archlld_tls_view> tls()const{archlld_tls_view t{};if(archlld_prepared_image_tls(image_.get(),&t))return {};return t;}
    archlld_lifecycle_view lifecycle(size_t n)const{archlld_lifecycle_view l{};if(archlld_prepared_image_lifecycle(image_.get(),n,&l))throw Error("lifecycle out of range");return l;}
    archlld_fixup_view fixup(size_t n)const{archlld_fixup_view f{};if(archlld_prepared_image_fixup(image_.get(),n,&f))throw Error("fixup out of range");return f;}
    archlld_layout_proof_view layout_proof(size_t n)const{archlld_layout_proof_view v{};if(archlld_prepared_image_layout_proof(image_.get(),n,&v))throw Error("layout proof out of range");return v;}
    void verify()const{checked(context_,archlld_prepared_image_verify(context_.get(),image_.get()));}
    Result tls_block()const{archlld_result* r=nullptr;checked(context_,archlld_prepared_image_tls_block(context_.get(),image_.get(),&r));return Result(r);}
    void materialize(MemoryProvider& p)const;
};
namespace detail {
struct ProviderBridge {
    MemoryProvider& provider;std::exception_ptr error;
    template<class F>static int run(void* self,F f)noexcept{
        auto& b=*static_cast<ProviderBridge*>(self);try{f(b.provider);return 0;}catch(...){b.error=std::current_exception();return -1;}
    }
    static int begin(void* u,const archlld_image_info* i)noexcept{return run(u,[&](auto& p){p.begin(*i);});}
    static int reserve(void* u,uint64_t a,uint64_t n)noexcept{return run(u,[&](auto& p){p.reserve(a,n);});}
    static int write(void* u,uint64_t a,const uint8_t* d,size_t n)noexcept{return run(u,[&](auto& p){p.write(a,{d,n});});}
    static int zero(void* u,uint64_t a,uint64_t n)noexcept{return run(u,[&](auto& p){p.zero(a,n);});}
    static int protect(void* u,uint64_t a,uint64_t n,uint32_t m)noexcept{return run(u,[&](auto& p){p.protect(a,n,m);});}
    static int commit(void* u)noexcept{return run(u,[&](auto& p){p.commit();});}
    static void abort(void* u)noexcept{static_cast<ProviderBridge*>(u)->provider.abort();}
};
struct ResolverBridge {
    const Resolver& resolver;std::exception_ptr error;
    static int call(void* u,const char* m,const char* s,uint64_t* out)noexcept{
        auto& b=*static_cast<ResolverBridge*>(u);
        try{if(!b.resolver)return -1;auto address=b.resolver(m,s);if(!address)return -1;*out=*address;return 0;}
        catch(...){b.error=std::current_exception();return -1;}
    }
};
}
inline void PreparedImage::materialize(MemoryProvider& p)const{
    detail::ProviderBridge b{p,{}};
    archlld_memory_provider provider{ARCHLLD_EMBED_ABI_VERSION,sizeof(archlld_memory_provider),&b,
        b.begin,b.reserve,b.write,b.zero,b.protect,b.commit,b.abort};
    auto code=archlld_prepared_image_materialize(context_.get(),image_.get(),&provider);
    if(b.error)std::rethrow_exception(b.error);checked(context_,code);
}
class Plan {
    Handle<archlld_plan,archlld_plan_free> handle_{nullptr,archlld_plan_free};
    friend class AddressSpace;
    explicit Plan(archlld_plan* p):handle_(p,archlld_plan_free){}
};
class Lease {
    Context context_;Handle<archlld_lease,archlld_lease_free> handle_{nullptr,archlld_lease_free};
    friend class AddressSpace;
    Lease(Context c,archlld_lease* p):context_(std::move(c)),handle_(p,archlld_lease_free){}
public:
    Result read(uint64_t address,size_t count)const{archlld_result* r=nullptr;checked(context_,archlld_lease_read(context_.get(),handle_.get(),address,count,&r));return Result(r);}
};
struct Module {
    std::string name,format;
    std::vector<uint8_t> bytes;
    uint64_t base=0;
    std::optional<uint32_t> tls_index;
};
using ModuleProvider=std::function<std::optional<Module>(std::string_view)>;
class PlanGroup {
    Context context_;
    Handle<archlld_plan_group,archlld_plan_group_free> handle_{nullptr,archlld_plan_group_free};
    PlanGroup(Context c,archlld_plan_group* p):context_(std::move(c)),handle_(p,archlld_plan_group_free){}
    friend class AddressSpace;
public:
    size_t size()const{return archlld_plan_group_size(handle_.get());}
    PreparedImage image(size_t i)const{archlld_prepared_image* p=nullptr;checked(context_,archlld_plan_group_image(context_.get(),handle_.get(),i,&p));return PreparedImage(context_,p);}
    std::string_view module(size_t i)const{auto p=archlld_plan_group_name(handle_.get(),i);if(!p)throw Error("module out of range");return p;}
};
class AddressSpace {
    Context context_;Handle<archlld_space,archlld_space_free> handle_{nullptr,archlld_space_free};
public:
    explicit AddressSpace(Context context):context_(std::move(context)),handle_(archlld_space_new(),archlld_space_free){if(!handle_)throw Error("address space allocation failed");}
    uint64_t version()const{return archlld_space_version(handle_.get());}
    Plan plan(const PreparedImage& image,std::string_view name={})const{
        auto s=owned(name);archlld_plan* p=nullptr;checked(context_,archlld_prepared_image_plan(context_.get(),handle_.get(),image.image_.get(),s.empty()?nullptr:s.c_str(),&p));return Plan(p);
    }
    PlanGroup prepare_pe_group(std::string_view root,const ModuleProvider& provider,const Resolver& external={}){
        struct Bridge {
            const ModuleProvider& provider;std::optional<Module> latest;std::exception_ptr error;
            static int get(void* u,const char* name,archlld_module_source* out)noexcept{
                auto& b=*static_cast<Bridge*>(u);
                try{b.latest=b.provider(name);if(!b.latest)return -1;auto& m=*b.latest;
                    *out={{m.name.c_str(),m.bytes.data(),m.bytes.size()},m.format.c_str(),m.base,m.tls_index.has_value(),m.tls_index.value_or(0)};return 0;
                }catch(...){b.error=std::current_exception();return -1;}
            }
        };
        Bridge bridge{provider,{},{}};detail::ResolverBridge resolver{external,{}};
        auto n=owned(root);archlld_plan_group* group=nullptr;
        auto code=archlld_prepare_pe_group(context_.get(),handle_.get(),n.c_str(),bridge.get,&bridge,external?resolver.call:nullptr,&resolver,&group);
        if(bridge.error||resolver.error){archlld_plan_group_free(group);std::rethrow_exception(bridge.error?bridge.error:resolver.error);}
        checked(context_,code);return PlanGroup(context_,group);
    }
    Plan replacement(const PreparedImage& image,std::string_view name)const{
        auto s=owned(name);archlld_plan* p=nullptr;checked(context_,archlld_prepared_image_replace_plan(context_.get(),handle_.get(),image.image_.get(),s.c_str(),&p));return Plan(p);
    }
    void commit(const PlanGroup& group){checked(context_,archlld_plan_group_commit(context_.get(),handle_.get(),group.handle_.get()));}
    void commit(const Plan& p){checked(context_,archlld_space_commit(context_.get(),handle_.get(),p.handle_.get()));}
    void commit(std::span<const Plan> plans){
        std::vector<const archlld_plan*> pointers;for(auto& p:plans)pointers.push_back(p.handle_.get());
        checked(context_,archlld_space_commit_batch(context_.get(),handle_.get(),pointers.data(),pointers.size()));
    }
    Lease lease(std::string_view name)const{
        auto s=owned(name);archlld_lease* p=nullptr;checked(context_,archlld_space_lease(context_.get(),handle_.get(),s.c_str(),&p));return Lease(context_,p);
    }
    void unload(std::string_view name){auto s=owned(name);checked(context_,archlld_space_unload(context_.get(),handle_.get(),s.c_str()));}
};
class Session {
    Context context_;Handle<archlld_session,archlld_session_close> handle_{nullptr,archlld_session_close};
public:
    Session(Context c,std::string_view path):context_(std::move(c)){auto s=owned(path);archlld_session* p=nullptr;checked(context_,archlld_session_open(context_.get(),s.c_str(),&p));handle_.reset(p);}
    Result link(std::string_view name,std::span<const archlld_input> inputs,const archlld_options* opts=nullptr){auto s=owned(name);archlld_result* r=nullptr;checked(context_,archlld_session_link(context_.get(),handle_.get(),s.c_str(),inputs.data(),inputs.size(),opts,&r));return Result(r);}
    Result link_ex(std::string_view name,std::span<const archlld_input> inputs,const archlld_link_config& config){auto s=owned(name);archlld_result* r=nullptr;checked(context_,archlld_session_link_ex(context_.get(),handle_.get(),s.c_str(),inputs.data(),inputs.size(),&config,&r));return Result(r);}
    Result history(std::string_view name){auto s=owned(name);archlld_result* r=nullptr;checked(context_,archlld_session_history(context_.get(),handle_.get(),s.c_str(),&r));return Result(r);}
    Result compare(uint64_t left,uint64_t right){archlld_result* r=nullptr;checked(context_,archlld_session_compare(context_.get(),handle_.get(),left,right,&r));return Result(r);}
    void fork(std::string_view name,uint64_t rev){auto s=owned(name);checked(context_,archlld_session_fork(context_.get(),handle_.get(),s.c_str(),rev));}
    void restore(std::string_view name,uint64_t expected,uint64_t rev){auto s=owned(name);checked(context_,archlld_session_restore(context_.get(),handle_.get(),s.c_str(),expected,rev));}
};
class SystemLibrary {
    Context context_;Handle<archlld_library,archlld_system_close> handle_{nullptr,archlld_system_close};
public:
    SystemLibrary(Context c,std::string_view path):context_(std::move(c)){auto s=owned(path);archlld_library* p=nullptr;checked(context_,archlld_system_open(context_.get(),s.c_str(),&p));handle_.reset(p);}
    void* symbol(std::string_view name){auto s=owned(name);void* p=nullptr;checked(context_,archlld_system_symbol(context_.get(),handle_.get(),s.c_str(),&p));return p;}
};
class Engine {
    Context context_;
public:
    explicit Engine(std::string_view formats):context_(archlld_open(owned(formats).c_str()),archlld_close){if(!context_)throw Error("cannot open ArchBFO catalogue");}
    static uint64_t capabilities(){return archlld_capabilities();}
    PreparedImage prepare(const archlld_input& in,const archlld_prepare_options* opts=nullptr,const Resolver& resolver={}){
        detail::ResolverBridge b{resolver,{}};archlld_prepared_image* p=nullptr;
        auto code=archlld_prepare_image(context_.get(),&in,opts,resolver?b.call:nullptr,&b,&p);
        if(b.error){archlld_prepared_image_free(p);std::rethrow_exception(b.error);}checked(context_,code);return PreparedImage(context_,p);
    }
    Result link(std::span<const archlld_input> inputs,const archlld_options* opts=nullptr){
        archlld_result* r=nullptr;checked(context_,archlld_link(context_.get(),inputs.data(),inputs.size(),opts,&r));return Result(r);
    }
    Result link_ex(std::span<const archlld_input> inputs,const archlld_link_config& config){archlld_result* r=nullptr;checked(context_,archlld_link_ex(context_.get(),inputs.data(),inputs.size(),&config,&r));return Result(r);}
    Result inspect(const archlld_input& in,std::string_view format={}){
        auto s=owned(format);archlld_result* r=nullptr;checked(context_,archlld_inspect(context_.get(),&in,s.c_str(),&r));return Result(r);
    }
    Result debug_report(const archlld_input& in){archlld_result* r=nullptr;checked(context_,archlld_debug_report(context_.get(),&in,&r));return Result(r);}
    Result source(const archlld_input& in,uint64_t address){archlld_result* r=nullptr;checked(context_,archlld_debug_source(context_.get(),&in,address,&r));return Result(r);}
    void verify(const archlld_input& in,std::string_view proof){auto s=owned(proof);checked(context_,archlld_verify(context_.get(),&in,s.c_str()));}
    AddressSpace address_space(){return AddressSpace(context_);}
    Session session(std::string_view path){return Session(context_,path);}
    SystemLibrary system_library(std::string_view path){return SystemLibrary(context_,path);}
};
}
