#include <ged/ged.h>
#include <ged/runtime.hpp>
#include <edir/reference.hpp>
#include <algorithm>
#include <cstdio>
#include <new>
#include <stdexcept>
#include <variant>
struct ged_runtime {ged::Runtime value;};
struct ged_session {ged::Session value;std::string json;};
struct ged_stream {std::unique_ptr<edir::StreamDecoder> value;};
struct ged_encoder {std::unique_ptr<edir::StreamEncoder> value;};
struct ged_catalog {std::vector<std::string> names;};
struct ged_result {
    std::variant<edir::EncodeResult,edir::DecodeResult> value;
    std::optional<edir::StreamPeek> peek;
};
namespace {
static_assert(static_cast<int>(edir::Status::ok)==GED_OK &&
    static_cast<int>(edir::Status::need_more)==GED_NEED_MORE &&
    static_cast<int>(edir::Status::invalid)==GED_INVALID &&
    static_cast<int>(edir::Status::unsupported)==GED_UNSUPPORTED &&
    static_cast<int>(edir::Status::ambiguous)==GED_AMBIGUOUS &&
    static_cast<int>(edir::Status::reserved)==GED_RESERVED &&
    static_cast<int>(edir::Status::limit)==GED_LIMIT &&
    static_cast<int>(edir::Status::bad_profile)==GED_BAD_PROFILE &&
    static_cast<int>(edir::Status::bad_operands)==GED_BAD_OPERANDS &&
    static_cast<int>(edir::Status::not_found)==GED_NOT_FOUND);
void error(ged_error* e,const char* s) noexcept {if(e)std::snprintf(e->message,sizeof e->message,"%s",s?s:"");}
void require(bool v){if(!v)throw std::invalid_argument("null or malformed GED argument");}
template<class F> auto pointer(ged_error* e,F&& f) noexcept -> decltype(f()){
    error(e,"");try{return f();}catch(const std::exception& ex){error(e,ex.what());}catch(...){error(e,"unknown GED exception");}return nullptr;
}
template<class F> ged_status status(ged_error* e,F&& f) noexcept {
    error(e,"");try{return f();}catch(const std::length_error& ex){error(e,ex.what());return GED_LIMIT;}
    catch(const std::out_of_range& ex){error(e,ex.what());return GED_NOT_FOUND;}
    catch(const edir::SerializationError& ex){error(e,ex.what());return GED_BAD_PROFILE;}
    catch(const std::invalid_argument& ex){error(e,ex.what());return GED_INVALID;}
    catch(const std::exception& ex){error(e,ex.what());return GED_ERROR;}
    catch(...){error(e,"unknown GED exception");return GED_ERROR;}
}
ged_status cv(edir::Status s) noexcept{return static_cast<ged_status>(s);}
edir::Status reverse(ged_status s) noexcept {
    return s>=GED_OK&&s<=GED_NOT_FOUND?static_cast<edir::Status>(s):edir::Status::invalid;
}
template<class T> std::span<const T> span(const T* p,size_t n){require(p||!n);return {p,n};}
std::vector<edir::Binding> bindings(const ged_binding* b,size_t n) {
    std::vector<edir::Binding> out;
    for(auto& x:span(b,n))if(x.symbol)out.emplace_back(edir::Symbol{x.symbol,x.addend});else out.emplace_back(x.value);
    return out;
}
ged::Context ctx(const ged_context* c){
    ged::Context x;if(!c)return x;
    require(c->struct_size>=sizeof(*c));if(c->mode)x.mode=c->mode;x.use_defaults=c->use_defaults!=0;
    for(auto v:span(c->features,c->feature_count)){require(v);x.features.emplace_back(v);}return x;
}
const edir::Form* form(const ged_session* s,size_t i) noexcept{
    return s&&i<s->value.profile().forms.size()?&s->value.profile().forms[i]:nullptr;
}
const edir::EncodeResult* enc(const ged_result* r) noexcept{return r?std::get_if<edir::EncodeResult>(&r->value):nullptr;}
const edir::DecodeResult* dec(const ged_result* r) noexcept{return r?std::get_if<edir::DecodeResult>(&r->value):nullptr;}
template<class T> ged_result* result(T&& r){return new ged_result{std::forward<T>(r),{}};}
class CProvider final: public ged::Provider {
    ged_provider_v1 v_;
public:
    bool owned=false;
    explicit CProvider(ged_provider_v1 v):v_(v){}
    ~CProvider() override{if(owned&&v_.release)v_.release(v_.user);}
    static std::vector<const char*> features(const edir::Context& c) {
        std::vector<const char*> f;for(auto& x:c.features)f.push_back(x.c_str());return f;
    }
    edir::EncodeResult encode(const edir::Profile& p,const edir::Context& c,const edir::Form& f,std::span<const uint64_t> args)const override{
        edir::EncodeResult r;r.form_id=f.id;
        if(!v_.encode){r.status=edir::Status::unsupported;return r;}
        auto fs=features(c);r.bytes.resize(p.max_bytes);size_t n=0;
        r.status=reverse(v_.encode(v_.user,p.name.c_str(),c.mode.c_str(),fs.data(),fs.size(),f.id.c_str(),args.data(),args.size(),r.bytes.data(),r.bytes.size(),&n));
        if(n>r.bytes.size()){r.status=edir::Status::invalid;n=0;}r.bytes.resize(n);return r;
    }
    edir::DecodeResult decode(const edir::Profile& p,const edir::Context& c,const edir::Form& f,std::span<const uint8_t> in)const override{
        edir::DecodeResult r;r.form_id=f.id;r.mnemonic=f.mnemonic;
        if(!v_.decode){r.status=edir::Status::unsupported;return r;}
        auto fs=features(c);r.operands.resize(f.operands.size());
        size_t used=0,required=0;
        r.status=reverse(v_.decode(v_.user,p.name.c_str(),c.mode.c_str(),fs.data(),fs.size(),f.id.c_str(),in.data(),in.size(),r.operands.data(),r.operands.size(),&used,&required));
        if(used>in.size()){r.status=edir::Status::invalid;used=0;}
        r.consumed=used;r.required=required;r.original.assign(in.begin(),in.begin()+used);return r;
    }
};
}
extern "C" {
uint32_t ged_abi_version(void){return GED_ABI_VERSION;}
const char* ged_status_name(ged_status s){
    switch(s){case GED_END:return "end";case GED_ERROR:return "error";default:return edir::status_name(reverse(s)).data();}
}
void ged_limits_init(ged_limits* l){if(l){ged::Limits v;*l={sizeof(*l),v.profiles,v.compiled_contexts,v.decode_cache_entries,v.max_forms,v.max_profile_bytes,v.max_stream_bytes,int(v.byte_table)};}}
void ged_context_init(ged_context* c){if(c)*c={sizeof(*c),nullptr,nullptr,0,1,0};}
ged_runtime* ged_runtime_create(const ged_limits* l,ged_error* e){return pointer(e,[&](){
    ged::Limits v;if(l){require(l->struct_size>=sizeof(*l));v={l->profiles,l->compiled_contexts,l->decode_cache_entries,l->max_forms,l->max_profile_bytes,l->max_stream_bytes,l->byte_table!=0};}return new ged_runtime{ged::Runtime(v)};});}
void ged_runtime_destroy(ged_runtime* r){delete r;}
ged_status ged_load_file(ged_runtime* r,const char* p,int replace,uint64_t* rev,ged_error* e){return status(e,[&](){require(r&&p);auto v=r->value.load(p,replace);if(rev)*rev=v;return GED_OK;});}
ged_status ged_load_json(ged_runtime* r,const char* p,size_t n,int replace,uint64_t* rev,ged_error* e){return status(e,[&](){require(r&&(p||!n));auto v=r->value.load_json({p?p:"",n},replace);if(rev)*rev=v;return GED_OK;});}
ged_status ged_load_binary(ged_runtime* r,const uint8_t* p,size_t n,int replace,uint64_t* rev,ged_error* e){return status(e,[&](){require(r);auto v=r->value.load_binary(span(p,n),replace);if(rev)*rev=v;return GED_OK;});}
ged_status ged_load_reference(ged_runtime* r,const char* n,int replace,uint64_t* rev,ged_error* e){return status(e,[&](){require(r&&n);auto v=r->value.install(edir::reference_profile(n),replace);if(rev)*rev=v;return GED_OK;});}
ged_status ged_derive_json(ged_runtime* r,const char* base,const char* p,size_t n,uint64_t* rev,ged_error* e){return status(e,[&](){require(r&&base&&(p||!n));edir::SerializationLimits l;l.max_bytes=r->value.limits().max_profile_bytes;auto v=r->value.derive(base,edir::overlay_from_json({p?p:"",n},l));if(rev)*rev=v;return GED_OK;});}
ged_status ged_remove(ged_runtime* r,const char* n,ged_error* e){return status(e,[&](){require(r&&n);return r->value.remove(n)?GED_OK:GED_NOT_FOUND;});}
ged_status ged_register_provider(ged_runtime* r,const char* n,const ged_provider_v1* v,ged_error* e){
    return status(e,[&](){require(r&&n&&v&&v->struct_size>=sizeof(*v)&&v->abi_version==GED_ABI_VERSION&&(v->encode||v->decode));
    auto p=std::make_shared<CProvider>(*v);r->value.register_provider(n,p);p->owned=true;return GED_OK;});}
ged_status ged_unregister_provider(ged_runtime* r,const char* n,ged_error* e){return status(e,[&](){require(r&&n);return r->value.unregister_provider(n)?GED_OK:GED_NOT_FOUND;});}
ged_catalog* ged_catalog_create(const ged_runtime* r,ged_error* e){return pointer(e,[&](){require(r);return new ged_catalog{r->value.profiles()};});}
void ged_catalog_destroy(ged_catalog* c){delete c;}
size_t ged_catalog_count(const ged_catalog* c){return c?c->names.size():0;}
const char* ged_catalog_name(const ged_catalog* c,size_t i){return c&&i<c->names.size()?c->names[i].c_str():nullptr;}
ged_session* ged_open(const ged_runtime* r,const char* n,const ged_context* c,ged_error* e){return pointer(e,[&](){require(r&&n);auto s=r->value.open(n,ctx(c),c&&c->allow_external);auto j=edir::to_json(s.profile());return new ged_session{std::move(s),std::move(j)};});}
void ged_session_destroy(ged_session* s){delete s;}
uint64_t ged_session_revision(const ged_session* s){return s?s->value.revision():0;}
const char* ged_session_profile_json(const ged_session* s){return s?s->json.c_str():nullptr;}
const char* ged_session_name(const ged_session* s){return s?s->value.profile().name.c_str():nullptr;}
const char* ged_session_architecture(const ged_session* s){return s?s->value.profile().architecture.c_str():nullptr;}
const char* ged_session_mode(const ged_session* s){return s?s->value.context().mode.c_str():nullptr;}
size_t ged_session_feature_count(const ged_session* s){return s?s->value.context().features.size():0;}
const char* ged_session_feature(const ged_session* s,size_t i){return s&&i<s->value.context().features.size()?s->value.context().features[i].c_str():nullptr;}
size_t ged_session_form_count(const ged_session* s){return s?s->value.profile().forms.size():0;}
const char* ged_session_form_id(const ged_session* s,size_t i){auto f=form(s,i);return f?f->id.c_str():nullptr;}
const char* ged_session_form_mnemonic(const ged_session* s,size_t i){auto f=form(s,i);return f?f->mnemonic.c_str():nullptr;}
size_t ged_session_operand_count(const ged_session* s,size_t i){auto f=form(s,i);return f?f->operands.size():0;}
const char* ged_session_operand_name(const ged_session* s,size_t i,size_t j){auto f=form(s,i);return f&&j<f->operands.size()?f->operands[j].name.c_str():nullptr;}
int ged_session_form_active(const ged_session* s,size_t i){auto f=form(s,i);return f&&edir::active(*f,s->value.context());}
ged_result* ged_encode(const ged_session* s,const char* id,const uint64_t* p,size_t n,ged_error* e){return pointer(e,[&](){require(s&&id);return result(s->value.encode(id,span(p,n)));});}
ged_result* ged_encode_mnemonic(const ged_session* s,const char* id,const uint64_t* p,size_t n,ged_error* e){return pointer(e,[&](){require(s&&id);return result(s->value.encode_mnemonic(id,span(p,n)));});}
ged_result* ged_encode_symbolic(const ged_session* s,const char* id,const ged_binding* p,size_t n,ged_error* e){return pointer(e,[&](){require(s&&id);return result(s->value.encode_symbolic(id,bindings(p,n)));});}
ged_result* ged_decode(const ged_session* s,const uint8_t* p,size_t n,ged_error* e){return pointer(e,[&](){require(s);return result(s->value.decode(span(p,n)));});}
ged_result* ged_decode_external(const ged_session* s,const char* id,const uint8_t* p,size_t n,ged_error* e){return pointer(e,[&](){require(s&&id);return result(s->value.decode_external(id,span(p,n)));});}
ged_result* ged_reencode(const ged_session* s,const ged_result* r,int exact,ged_error* e){return pointer(e,[&](){require(s&&dec(r));return result(exact?s->value.exact(*dec(r)):s->value.canonical(*dec(r)));});}
ged_result* ged_relocate(const ged_session* s,const ged_result* r,const ged_binding* p,size_t n,uint64_t a,ged_resolver resolver,void* user,ged_error* e){
    return pointer(e,[&](){
        require(s&&enc(r));
        edir::SymbolResolver resolve;
        if(resolver)resolve=[&](std::string_view name)->std::optional<uint64_t>{
            uint64_t value=0;
            std::string key(name);
            return resolver(user,key.c_str(),&value)?std::optional<uint64_t>(value):std::nullopt;
        };
        return result(s->value.relocate(*enc(r),bindings(p,n),a,resolve));
    });
}
void ged_result_destroy(ged_result* r){delete r;}
ged_status ged_result_status(const ged_result* r){if(!r)return GED_INVALID;if(r->peek&&r->peek->end_of_stream())return GED_END;return enc(r)?cv(enc(r)->status):cv(dec(r)->status);}
const char* ged_result_message(const ged_result* r){return enc(r)?enc(r)->message.c_str():dec(r)?dec(r)->message.c_str():nullptr;}
const char* ged_result_form(const ged_result* r){return enc(r)?enc(r)->form_id.c_str():dec(r)?dec(r)->form_id.c_str():nullptr;}
const char* ged_result_mnemonic(const ged_result* r){return dec(r)?dec(r)->mnemonic.c_str():nullptr;}
const uint8_t* ged_result_bytes(const ged_result* r,size_t* n){const auto* b=enc(r)?&enc(r)->bytes:dec(r)?&dec(r)->original:nullptr;if(n)*n=b?b->size():0;return b?b->data():nullptr;}
const uint8_t* ged_result_lookahead(const ged_result* r,size_t* n){auto d=dec(r);if(n)*n=d?d->lookahead.size():0;return d?d->lookahead.data():nullptr;}
const uint64_t* ged_result_operands(const ged_result* r,size_t* n){auto d=dec(r);if(n)*n=d?d->operands.size():0;return d?d->operands.data():nullptr;}
size_t ged_result_consumed(const ged_result* r){return dec(r)?dec(r)->consumed:0;}
size_t ged_result_required(const ged_result* r){return dec(r)?dec(r)->required:0;}
size_t ged_result_fixup_count(const ged_result* r){return enc(r)?enc(r)->fixups.size():0;}
ged_status ged_result_fixup(const ged_result* r,size_t i,ged_fixup* out){
    auto x=enc(r);if(!x||!out||i>=x->fixups.size())return GED_INVALID;
    auto& f=x->fixups[i];*out={f.operand.c_str(),f.symbol.c_str(),f.kind.c_str(),f.addend,f.pc_bias,f.scale,f.width,(uint8_t)f.is_signed,(uint8_t)f.pc_relative,(uint8_t)f.use_instruction_end,f.slices.size()};return GED_OK;}
ged_status ged_result_slice(const ged_result* r,size_t i,size_t j,ged_slice* out){
    auto x=enc(r);if(!x||!out||i>=x->fixups.size()||j>=x->fixups[i].slices.size())return GED_INVALID;
    auto& s=x->fixups[i].slices[j];*out={s.wire_bit,s.width,s.value_bit};return GED_OK;}
ged_stream* ged_stream_create(const ged_session* s,uint64_t a,ged_error* e){return pointer(e,[&](){require(s);return new ged_stream{s->value.decoder(a)};});}
void ged_stream_destroy(ged_stream* s){delete s;}
ged_status ged_stream_feed(ged_stream* s,const uint8_t* p,size_t n,ged_error* e){return status(e,[&](){require(s);return cv(s->value->feed(span(p,n)));});}
void ged_stream_finish(ged_stream* s){if(s)s->value->finish();}
ged_result* ged_stream_peek(const ged_stream* s,ged_error* e){return pointer(e,[&](){require(s);auto p=s->value->peek();return new ged_result{p.result(),std::move(p)};});}
ged_status ged_stream_consume(ged_stream* s,const ged_result* r,ged_error* e){
    return status(e,[&](){
        require(s&&r&&r->peek);
        auto consumed=s->value->consume(*r->peek);
        return consumed==edir::Status::need_more&&r->peek->end_of_stream()?GED_END:cv(consumed);
    });
}
ged_status ged_stream_discard(ged_stream* s,size_t n,ged_error* e){return status(e,[&](){require(s);return cv(s->value->discard(n));});}
uint64_t ged_stream_offset(const ged_stream* s){return s?s->value->offset():0;}
size_t ged_stream_buffered(const ged_stream* s){return s?s->value->buffered():0;}
int ged_result_truncated(const ged_result* r){return r&&r->peek&&r->peek->truncated();}
ged_status ged_session_cache_stats(const ged_session* s,ged_cache_stats* out){
    return status(nullptr,[&](){require(s&&out);auto v=s->value.cache_stats();*out={v.hits,v.misses,v.evictions,v.entries,v.table_hits};return GED_OK;});}
ged_encoder* ged_encoder_create(const ged_session* s,uint64_t a,ged_error* e){return pointer(e,[&](){require(s);return new ged_encoder{s->value.encoder(a)};});}
void ged_encoder_destroy(ged_encoder* s){delete s;}
ged_result* ged_encoder_append(ged_encoder* s,const char* id,const uint64_t* p,size_t n,int mnemonic,ged_error* e){
    return pointer(e,[&](){require(s&&id);auto out=std::make_unique<ged_result>();out->value=(mnemonic?s->value->append_mnemonic(id,span(p,n)):s->value->append_form(id,span(p,n))).result;return out.release();});}
ged_result* ged_encoder_append_decoded(ged_encoder* s,const ged_result* r,int exact,ged_error* e){
    return pointer(e,[&](){require(s&&dec(r));auto out=std::make_unique<ged_result>();out->value=(exact?s->value->append_exact(*dec(r)):s->value->append_canonical(*dec(r))).result;return out.release();});}
ged_result* ged_encoder_append_exact_sequence(ged_encoder* s,const ged_result*const* p,size_t n,ged_error* e){
    return pointer(e,[&](){require(s);if(n>s->value->max_buffer())throw std::length_error("GED sequence limit");std::vector<edir::DecodeResult> seq;for(auto v:span(p,n)){require(dec(v));seq.push_back(*dec(v));}
        auto out=std::make_unique<ged_result>();out->value=s->value->append_exact_sequence(seq).result;return out.release();});}
ged_result* ged_encoder_snapshot(const ged_encoder* s,ged_error* e){
    return pointer(e,[&](){require(s);edir::EncodeResult r;r.status=edir::Status::ok;r.bytes=s->value->snapshot();return result(std::move(r));});}
ged_result* ged_encoder_take(ged_encoder* s,ged_error* e){
    return pointer(e,[&](){require(s);auto out=std::make_unique<ged_result>();edir::EncodeResult r;r.status=edir::Status::ok;r.bytes=s->value->take();out->value=std::move(r);return out.release();});}
uint64_t ged_encoder_offset(const ged_encoder* s){return s?s->value->offset():0;}
size_t ged_encoder_buffered(const ged_encoder* s){return s?s->value->buffered():0;}
void ged_encoder_finish(ged_encoder* s){if(s)s->value->finish();}
ged_status ged_stream_set_context(ged_stream* s,const ged_context* c,ged_error* e){return status(e,[&](){require(s);return cv(s->value->set_context(ctx(c)));});}
ged_status ged_encoder_set_context(ged_encoder* s,const ged_context* c,ged_error* e){return status(e,[&](){require(s);return cv(s->value->set_context(ctx(c)));});}

}
