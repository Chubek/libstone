#include "embedding_internal.hpp"
#include <archlld/elf_loader.hpp>
#include <archlld/macho_loader.hpp>
#include <archlld/native_provider.hpp>
#include <limits>
using namespace archlld;
using namespace archlld::detail;
using namespace archlld::embed_detail;
namespace {
class Resolver final:public loader::GuestResolver {
    archlld_guest_resolver callback_;void* user_;
public:
    Resolver(archlld_guest_resolver callback,void* user):callback_(callback),user_(user){}
    std::optional<loader::Address> resolve(std::string_view module,std::string_view symbol)const override{
        if(!callback_)return {};
        std::string m(module),s(symbol);uint64_t addr=0;
        if(callback_(user_,m.c_str(),s.c_str(),&addr))return {};
        return addr;
    }
};
static void check(bool v,const char* explanation){if(!v)throw std::runtime_error(explanation);}
static void lifecycle(archlld_prepared_image& p,uint32_t kind,uint64_t address){
    if(address)p.lifecycle.push_back({kind,address});
}
static void pe_metadata(archlld_prepared_image& p,const std::vector<loader::PEExport>& exports){
    for(auto& e:exports){
        p.exports.push_back({e.name,e.forwarder,e.forwarder.empty()?archbfo::add(p.image.preferred_base,e.rva):0,e.ordinal,
             uint32_t(ARCHLLD_EXPORT_ORDINAL|(e.forwarder.empty()?0:ARCHLLD_EXPORT_FORWARDER))});
    }
    if(auto& t=p.image.pe_tls;t){
        p.tls=TLS{t->initial,t->zero_fill,t->alignment,t->index_address,t->index};
    }
    for(auto e:p.image.pe_attach)lifecycle(p,e.kind==loader::LifecycleKind::tls_callback?ARCHLLD_LIFECYCLE_TLS_CALLBACK:ARCHLLD_LIFECYCLE_ENTRY,e.address);
}
static void collect_elf_metadata(archlld_prepared_image& p,const loader::ElfPrepared& prepared){
    for(auto& e:prepared.exports)p.exports.push_back({e.name,{},e.address,0,0});
    if(auto& t=prepared.tls;t){
        check(t->initial.size()<=t->size,"invalid ELF TLS extent");
        p.tls=TLS{t->initial,t->size-t->initial.size(),t->alignment,0,{}};
    }
    for(auto address:prepared.initializers)lifecycle(p,ARCHLLD_LIFECYCLE_INIT,address);
    if(p.image.entry)lifecycle(p,ARCHLLD_LIFECYCLE_ENTRY,p.image.entry);
    for(auto address:prepared.finalizers)lifecycle(p,ARCHLLD_LIFECYCLE_FINI,address);
}
static void collect_macho_metadata(archlld_prepared_image& p,const archbfo::Object& object,uint64_t base){
    for(auto& e:loader::macho_exports(object)){
        bool forwarded=!e.reexport_module.empty();
        auto address=forwarded?0:e.absolute?e.address:archbfo::add(base,e.rva);
        p.exports.push_back({e.name,forwarded?e.reexport_module+"!"+e.reexport_name:std::string{},address,0,
                             uint32_t((e.absolute?ARCHLLD_EXPORT_ABSOLUTE:0)|(forwarded?ARCHLLD_EXPORT_FORWARDER:0))});
    }
    if(p.image.entry)lifecycle(p,ARCHLLD_LIFECYCLE_ENTRY,p.image.entry);
}

}
struct archlld_plan_group {loader::PEGraphPlan graph;};
extern "C" {
uint32_t archlld_embedding_abi_version(){return ARCHLLD_EMBED_ABI_VERSION;}
uint64_t archlld_capabilities(){
    uint64_t cap=ARCHLLD_CAP_ELF_PREPARE|ARCHLLD_CAP_PE_PREPARE|ARCHLLD_CAP_MACHO_PREPARE|
        ARCHLLD_CAP_HOST_MAPPING|ARCHLLD_CAP_SESSIONS|ARCHLLD_CAP_PROOF;
#ifdef ARCHLLD_WITH_YELLOWSTONE
    cap|=ARCHLLD_CAP_DWARF;
#endif
#ifdef ARCHLLD_WITH_IPCTK
    cap|=ARCHLLD_CAP_IPC;
#endif
    if(native_provider_available())cap|=ARCHLLD_CAP_NATIVE_PROVIDER;
    return cap;
}
archlld_prepare_options archlld_default_prepare_options(){
    return {ARCHLLD_EMBED_ABI_VERSION,sizeof(archlld_prepare_options),nullptr,0,1,ARCHLLD_IMAGE_PREPARE,0,0,1};
}
void archlld_prepared_image_free(archlld_prepared_image* p){delete p;}
int archlld_prepare_image(archlld_context* c,const archlld_input* in,const archlld_prepare_options* given,
                          archlld_guest_resolver callback,void* user,archlld_prepared_image** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{
        check(in&&out,"missing prepared image request");
        auto opts=archlld_default_prepare_options();
        if(given){check(given->abi_version==ARCHLLD_EMBED_ABI_VERSION&&given->struct_size>=sizeof(archlld_prepare_options),"incompatible preparation options");opts=*given;}
        check((opts.mode==ARCHLLD_IMAGE_INSPECT||opts.mode==ARCHLLD_IMAGE_PREPARE)&&(opts.use_preferred_base==0||opts.use_preferred_base==1)&&(opts.has_pe_tls_index==0||opts.has_pe_tls_index==1)&&(opts.proof_required==0||opts.proof_required==1),"invalid preparation options");
        auto object=c->registry.open(input(*in),opts.format?opts.format:"");
        auto p=std::make_unique<archlld_prepared_image>();p->name=in->name;p->image=loader::inspect(object);
        auto base=opts.use_preferred_base?p->image.preferred_base:opts.base;
        Resolver resolver(callback,user);
        if(opts.mode==ARCHLLD_IMAGE_PREPARE){
            if(p->image.format=="pe32"||p->image.format=="pe64"){
                p->image=loader::prepare_pe(object,base,resolver,opts.has_pe_tls_index?std::optional<unsigned>(opts.pe_tls_index):std::nullopt);
                pe_metadata(*p,loader::pe_exports(object));
            }else if(p->image.format.starts_with("elf")){
                auto prepared=loader::prepare_elf(object,base,resolver);
                p->image=std::move(prepared.image);
                // ELF-specific metadata is projected below.
                collect_elf_metadata(*p,prepared);
            }else if(p->image.format.starts_with("macho")){
                p->image=loader::prepare_macho(object,base,resolver);
                collect_macho_metadata(*p,object,base);
            }else throw std::runtime_error("unsupported prepared image format");
            p->prepared=true;if(opts.proof_required)certify_image(*p);
        }else{
            // Inspection is deliberately not a bound image. Do not silently
            // shift absolute addresses or call guest resolvers.
            check(opts.use_preferred_base||base==p->image.preferred_base,"inspection does not rebase image bytes");
            if(p->image.format=="pe32"||p->image.format=="pe64")pe_metadata(*p,loader::pe_exports(object));
        }
        *out=p.release();
    });
}
int archlld_prepared_image_info(const archlld_prepared_image* p,archlld_image_info* out){
    if(!p||!out)return -1;
    auto& i=p->image;*out={p->name.c_str(),i.format.c_str(),i.preferred_base,i.entry,i.regions.size(),
        i.imports.size(),i.bindings.size(),p->exports.size(),p->lifecycle.size(),i.fixups.size(),p->layout_proofs.size(),p->prepared,p->tls.has_value(),i.fixed_base,p->proof_checked};return 0;
}
int archlld_prepared_image_region(const archlld_prepared_image* p,size_t n,archlld_region_view* out){
    if(!p||!out||n>=p->image.regions.size())return -1;auto& r=p->image.regions[n];
    *out={r.address,r.size,r.permissions,r.contents.data(),r.contents.size()};return 0;
}
const char* archlld_prepared_image_import(const archlld_prepared_image* p,size_t n){
    return p&&n<p->image.imports.size()?p->image.imports[n].c_str():nullptr;
}
int archlld_prepared_image_binding(const archlld_prepared_image* p,size_t n,archlld_binding_view* out){
    if(!p||!out||n>=p->image.bindings.size())return -1;auto& b=p->image.bindings[n];
    *out={b.module.c_str(),b.symbol.c_str(),b.slot,b.address,b.ordinal.value_or(0),b.ordinal.has_value(),b.delayed};return 0;
}
int archlld_prepared_image_export(const archlld_prepared_image* p,size_t n,archlld_export_view* out){
    if(!p||!out||n>=p->exports.size())return -1;auto& e=p->exports[n];*out={e.name.c_str(),e.forwarder.c_str(),e.address,e.ordinal,e.flags};return 0;
}
int archlld_prepared_image_tls(const archlld_prepared_image* p,archlld_tls_view* out){
    if(!p||!out||!p->tls)return -1;auto& t=*p->tls;*out={t.initial.data(),t.initial.size(),t.zero_fill,t.alignment,t.index_address,t.index.value_or(0),t.index.has_value()};return 0;
}
int archlld_prepared_image_lifecycle(const archlld_prepared_image* p,size_t n,archlld_lifecycle_view* out){
    if(!p||!out||n>=p->lifecycle.size())return -1;*out=p->lifecycle[n];return 0;
}
int archlld_prepared_image_fixup(const archlld_prepared_image* p,size_t n,archlld_fixup_view* out){
    if(!p||!out||n>=p->image.fixups.size())return -1;auto& f=p->image.fixups[n];
    *out={f.kind.c_str(),n<p->fixup_proofs.size()?p->fixup_proofs[n].c_str():nullptr,f.address,f.symbol,f.encoded,f.addend,f.bits,f.pc_relative,f.is_signed};return 0;
}
int archlld_prepared_image_layout_proof(const archlld_prepared_image* p,size_t n,archlld_layout_proof_view* out){
    if(!p||!out||n>=p->layout_proofs.size())return -1;auto& e=p->layout_proofs[n];auto& l=e.claim;
    *out={l.start,l.size,l.end,l.alignment,l.prior_end,e.certificate.c_str()};return 0;
}
int archlld_prepared_image_verify(archlld_context* c,const archlld_prepared_image* p){
    return invoke(c,[&]{check(p,"missing image");verify_image(*p);});
}
int archlld_prepared_image_tls_block(archlld_context* c,const archlld_prepared_image* p,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        check(p&&p->prepared&&p->tls.has_value(),"prepared TLS template required");
        auto& t=*p->tls;auto size=archbfo::add(t.zero_fill,t.initial.size());
        check(size<=64u<<20&&t.alignment&&!(t.alignment&(t.alignment-1)),"invalid TLS template extent");
        r.bytes=t.initial;r.bytes.resize(static_cast<size_t>(size),0);
        r.report="{\"size\":"+std::to_string(size)+",\"alignment\":"+std::to_string(t.alignment)+",\"zero_fill\":"+std::to_string(t.zero_fill)+"}";
    });
}
int archlld_prepared_image_plan(archlld_context* c,archlld_space* s,const archlld_prepared_image* i,const char* name,archlld_plan** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{check(s&&i&&out,"missing namespace publication");
        if(i->proof_checked)verify_image(*i);
        *out=new archlld_plan{s->space.plan(name?name:i->name,i->image,i->image.preferred_base)};
    });
}
int archlld_prepared_image_replace_plan(archlld_context* c,archlld_space* s,const archlld_prepared_image* i,const char* name,archlld_plan** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{check(s&&i&&i->prepared&&name&&out,"prepared replacement image required");
        if(i->proof_checked)verify_image(*i);
        *out=new archlld_plan{s->space.plan_replace(name,i->image,i->image.preferred_base)};
    });
}
int archlld_prepare_pe_group(archlld_context* c,archlld_space* s,const char* root,
                            archlld_module_provider provider,void* user,archlld_guest_resolver external,void* external_user,
                            archlld_plan_group** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{
        check(s&&root&&provider&&out,"missing dependency-group request");
        Resolver resolver(external,external_user);
        auto obtain=[&](std::string_view name)->std::optional<loader::PEModule>{
            std::string canonical(name);archlld_module_source source{};
            if(provider(user,canonical.c_str(),&source))return {};
            check(source.has_tls_index==0||source.has_tls_index==1,"invalid provider TLS metadata");
            auto object=c->registry.open(input(source.input),source.format?source.format:"");
            return loader::PEModule{std::move(object),source.base,source.has_tls_index?std::optional<unsigned>(source.tls_index):std::nullopt};
        };
        auto group=loader::prepare_pe_graph(s->space,root,obtain,external?&resolver:nullptr);
        // Reconstruct local arithmetic evidence before returning a group.
        for(auto& plan:group.plans){archlld_prepared_image candidate;candidate.name=plan.name();candidate.image=plan.image();candidate.prepared=true;certify_image(candidate);}
        *out=new archlld_plan_group{std::move(group)};
    });
}
void archlld_plan_group_free(archlld_plan_group* group){delete group;}
size_t archlld_plan_group_size(const archlld_plan_group* group){return group?group->graph.dependency_order.size():0;}
const char* archlld_plan_group_name(const archlld_plan_group* group,size_t index){
    return group&&index<group->graph.dependency_order.size()?group->graph.dependency_order[index].c_str():nullptr;
}
int archlld_plan_group_image(archlld_context* c,const archlld_plan_group* group,size_t index,archlld_prepared_image** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{
        check(group&&out&&index<group->graph.plans.size()&&index<group->graph.exports.size(),"invalid group image index");
        auto p=std::make_unique<archlld_prepared_image>();auto& plan=group->graph.plans[index];p->name=plan.name();p->image=plan.image();p->prepared=true;
        pe_metadata(*p,group->graph.exports[index]);certify_image(*p);*out=p.release();
    });
}
int archlld_plan_group_commit(archlld_context* c,archlld_space* s,const archlld_plan_group* group){
    return invoke(c,[&]{check(s&&group,"missing group");s->space.commit_batch(group->graph.plans);});
}
int archlld_prepared_image_materialize(archlld_context* c,const archlld_prepared_image* p,const archlld_memory_provider* provider){
    return invoke(c,[&]{
        check(p&&p->prepared&&provider,"materialization requires prepared image and provider");
        if(p->proof_checked)verify_image(*p);
        check(provider->abi_version==ARCHLLD_EMBED_ABI_VERSION&&provider->struct_size>=sizeof(archlld_memory_provider),"incompatible provider ABI");
        check(provider->begin&&provider->reserve&&provider->write&&provider->zero&&provider->protect&&provider->commit&&provider->abort,"incomplete memory provider");
        auto ops=*provider;uint64_t end=p->image.preferred_base;
        for(auto& r:p->image.regions){
            check(r.address>=end&&r.size&&r.contents.size()<=r.size&&!(r.permissions&~7u)&&(r.permissions&6u)!=6u,"invalid region or W^X violation");
            end=archbfo::add(r.address,r.size);
        }
        archlld_image_info info{};archlld_prepared_image_info(p,&info);
        check(!ops.begin(ops.user,&info),"provider begin rejected image");
        bool committed=false;
        try{
            for(auto& r:p->image.regions)check(!ops.reserve(ops.user,r.address,r.size),"provider reserve failed");
            for(auto& r:p->image.regions){
                if(!r.contents.empty())check(!ops.write(ops.user,r.address,r.contents.data(),r.contents.size()),"provider write failed");
                if(r.size>r.contents.size())check(!ops.zero(ops.user,archbfo::add(r.address,r.contents.size()),r.size-r.contents.size()),"provider zero failed");
            }
            for(auto& r:p->image.regions)check(!ops.protect(ops.user,r.address,r.size,r.permissions),"provider protect failed");
            check(!ops.commit(ops.user),"provider commit failed");committed=true;
        }catch(...){if(!committed){try{ops.abort(ops.user);}catch(...){}}throw;}
    });
}
const archlld_embedding_api* archlld_get_embedding_api(uint32_t version){
    static const archlld_embedding_api api={ARCHLLD_EMBED_ABI_VERSION,sizeof(archlld_embedding_api),archlld_capabilities,archlld_open,archlld_close,archlld_error,archlld_prepare_image,archlld_prepared_image_free,archlld_prepared_image_info,archlld_prepared_image_region,archlld_prepared_image_materialize,archlld_link,archlld_inspect,archlld_result_free,archlld_debug_source};
    return version==ARCHLLD_EMBED_ABI_VERSION?&api:nullptr;
}
}
