#include <ged/adapters.h>
#include <ged/adapters.hpp>
#include <cstdio>
struct ged_import {edir::adapters::ImportResult value;std::string json;};
namespace {
edir::adapters::ImportOptions options(const ged_import_options* o, bool archml=false){
    edir::adapters::ImportOptions v;
    if(o){
        if(o->struct_size<sizeof(*o)||!o->max_forms||!o->max_source_bytes)throw std::invalid_argument("invalid import options");
        v.max_forms=o->max_forms;v.max_source_bytes=o->max_source_bytes;
        if(archml&&o->preserve_archml_source_order)v.overlap_policy=edir::adapters::OverlapPolicy::preserve_source_order;
    }return v;
}
template<class F> ged_import* guarded(ged_error* e,F&& f) noexcept{
    if(e)e->message[0]=0;
    try{auto result=f();auto json=edir::to_json(result.profile);return new ged_import{std::move(result),std::move(json)};}
    catch(const std::exception& ex){if(e)std::snprintf(e->message,sizeof(e->message),"%s",ex.what());}
    catch(...){if(e)std::snprintf(e->message,sizeof(e->message),"import failed");}return nullptr;
}
}
extern "C" {
void ged_import_options_init(ged_import_options* o){if(o){edir::adapters::ImportOptions v;*o={sizeof(*o),v.max_source_bytes,v.max_forms,0};}}
ged_import* ged_import_file(ged_source_format f,const char* path,const ged_import_options* o,ged_error* e){
    return guarded(e,[&](){
        if(!path)throw std::invalid_argument("null import path");
        switch(f){case GED_ARCHML:return edir::adapters::import_archml(path,options(o,true));
        case GED_SIMPLE_ISA:return edir::adapters::import_simple_isa(path,options(o));}
        throw std::invalid_argument("unsupported import format");
    });
}
ged_import* ged_import_dsymspec(const struct dsymspec_target* p,const ged_import_options* o,ged_error* e){
    return guarded(e,[&](){if(!p)throw std::invalid_argument("null DSymspec target");return edir::adapters::import_dsymspec(*p,options(o));});
}
void ged_import_destroy(ged_import* p){delete p;}
const char* ged_import_json(const ged_import* p,size_t* n){if(n)*n=p?p->json.size():0;return p?p->json.c_str():nullptr;}
const char* ged_import_source_metadata(const ged_import* p,size_t* n){
    if(n)*n=p?p->value.source_metadata.size():0;
    return p?p->value.source_metadata.c_str():nullptr;
}
const char* ged_import_name(const ged_import* p){return p?p->value.profile.name.c_str():nullptr;}
size_t ged_import_codec_count(const ged_import* p){return p?p->value.codec_count():0;}
size_t ged_import_external_count(const ged_import* p){return p?p->value.external_count():0;}
size_t ged_import_metadata_count(const ged_import* p){return p?p->value.metadata_count():0;}
size_t ged_import_note_count(const ged_import* p){return p?p->value.notes.size():0;}
const char* ged_import_note_form(const ged_import* p,size_t i){return p&&i<p->value.notes.size()?p->value.notes[i].form_id.c_str():nullptr;}
const char* ged_import_note_code(const ged_import* p,size_t i){return p&&i<p->value.notes.size()?p->value.notes[i].code.c_str():nullptr;}
const char* ged_import_note_message(const ged_import* p,size_t i){return p&&i<p->value.notes.size()?p->value.notes[i].message.c_str():nullptr;}
size_t ged_import_variant_count(const ged_import* p){return p?p->value.variants.size():0;}
const char* ged_import_variant_form(const ged_import* p,size_t i){return p&&i<p->value.variants.size()?p->value.variants[i].form_id.c_str():nullptr;}
const char* ged_import_variant_source(const ged_import* p,size_t i){return p&&i<p->value.variants.size()?p->value.variants[i].source_id.c_str():nullptr;}
}
