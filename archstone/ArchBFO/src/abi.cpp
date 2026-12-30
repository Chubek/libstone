#include <archbfo/archbfo.hpp>
#include <archbfo/archbfo.h>
struct abfo_registry {archbfo::Registry value;};
struct abfo_object {archbfo::Object value;};
namespace {
thread_local std::string error;
template<class F> abfo_status guard(F f)noexcept{
    try{error.clear();f();return ABFO_OK;}catch(const std::exception& e){try{error=e.what();}catch(...){}return ABFO_ERROR;}catch(...){return ABFO_ERROR;}
}
const archbfo::Entity& entity(const abfo_object* o,abfo_role role,size_t i){
    archbfo::require(o&&role>=ABFO_SECTION&&role<=ABFO_MEMBER,"invalid entity request");
    for(auto& x:o->value.entities)if(unsigned(x.role)==unsigned(role)){if(!i)return x;--i;}
    throw archbfo::Error("entity index out of range");
}
}
extern "C" {
unsigned abfo_abi_version(void){return ARCHBFO_ABI_VERSION;}
const char* abfo_last_error(void){return error.c_str();}
abfo_registry* abfo_registry_create(void){abfo_registry* p=nullptr;guard([&]{p=new abfo_registry;});return p;}
void abfo_registry_destroy(abfo_registry* p){delete p;}
abfo_status abfo_install(abfo_registry* p,const char* s,size_t n){if(!p||!s)return ABFO_INVALID;return guard([&]{p->value.install(archbfo::derive({s,n},[&](auto name){return *p->value.get(name);}));});}
abfo_status abfo_install_bfoir(abfo_registry* p,const uint8_t* s,size_t n){if(!p||!s)return ABFO_INVALID;return guard([&]{p->value.install(archbfo::decode_bfoir({s,n}));});}
abfo_status abfo_install_provider(abfo_registry* p,const abfo_provider_v1* plugin){
    if(!p||!plugin||plugin->version!=ARCHBFO_ABI_VERSION||plugin->struct_size<sizeof(*plugin)||!plugin->descriptor)return ABFO_INVALID;
    return guard([&]{
        const uint8_t* bytes=nullptr;size_t n=0;int bfoir=0;
        archbfo::require(plugin->descriptor(plugin->context,&bytes,&n,&bfoir)==ABFO_OK&&bytes&&n<=archbfo::Limits{}.descriptor,"provider descriptor failed");
        p->value.install(bfoir?archbfo::decode_bfoir({bytes,n}):archbfo::compile({reinterpret_cast<const char*>(bytes),n}));
    });
}
abfo_status abfo_open(abfo_registry* p,const uint8_t* s,size_t n,const char* format,abfo_object** out){
    if(!out)return ABFO_INVALID;
    *out=nullptr;if(!p||(!s&&n)||n>archbfo::Limits{}.file)return ABFO_INVALID;
    return guard([&]{archbfo::Bytes bytes;if(n)bytes.assign(s,s+n);auto obj=p->value.open(std::move(bytes),format?format:"");*out=new abfo_object{std::move(obj)};});
}
void abfo_object_destroy(abfo_object* p){delete p;}
const char* abfo_object_format(const abfo_object* p){return p?p->value.format->name.c_str():nullptr;}
size_t abfo_entity_count(const abfo_object* p,abfo_role role){size_t n=0;if(p)for(auto& x:p->value.entities)n+=unsigned(x.role)==unsigned(role);return n;}
abfo_status abfo_entity_uint(const abfo_object* p,abfo_role role,size_t i,const char* key,uint64_t* out){
    if(!key||!out)return ABFO_INVALID;
    return guard([&]{auto& e=entity(p,role,i);auto it=e.integers.find(key);archbfo::require(it!=e.integers.end(),"missing field");*out=it->second;});
}
abfo_status abfo_entity_text(const abfo_object* p,abfo_role role,size_t i,const char* key,const char** out,size_t* n){
    if(!key||!out||!n)return ABFO_INVALID;
    return guard([&]{auto& e=entity(p,role,i);auto it=e.strings.find(key);archbfo::require(it!=e.strings.end(),"missing string");*out=it->second.data();*n=it->second.size();});
}
abfo_status abfo_entity_bytes(const abfo_object* p,abfo_role role,size_t i,const uint8_t** out,size_t* n){
    if(!out||!n)return ABFO_INVALID;
    return guard([&]{archbfo::require(role==ABFO_SECTION||role==ABFO_MEMBER||role==ABFO_SEGMENT,"entity has no contents");auto v=p->value.contents(entity(p,role,i));*out=v.data();*n=v.size();});
}
abfo_status abfo_exact_bytes(const abfo_object* p,const uint8_t** out,size_t* n){if(!p||!out||!n)return ABFO_INVALID;*out=p->value.native->data();*n=p->value.native->size();return ABFO_OK;}
}
