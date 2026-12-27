#include <edir/edir.h>
#include <edir/codec.hpp>
#include <edir/serialization.hpp>
#include <edir/profile.hpp>
#include <edir/stream.hpp>
#include <edir/relocation.hpp>
#include <algorithm>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

struct edir_profile { edir::Profile value; };
struct edir_codec { edir::Codec value; };
struct edir_instruction { edir::DecodeResult value; };
struct edir_encoding { edir::EncodeResult value; };
struct edir_stream_decoder {
    edir::StreamDecoder value;
    edir_stream_decoder(const edir::Codec& c,size_t max,uint64_t offset):value(c,max,offset){}
};

namespace {
constexpr std::size_t max_c_arguments=65536;
// C callers can supply arbitrary integer values for enum arguments. Inspect
// their representation before checking them against the API's constants.
template<class E> std::underlying_type_t<E> abi_value(const E& value) noexcept {
    std::underlying_type_t<E> raw;
    std::memcpy(&raw,&value,sizeof raw);
    return raw;
}
edir_status status(edir::Status value) noexcept {
    switch (value) {
        case edir::Status::ok:return EDIR_OK;
        case edir::Status::need_more:return EDIR_NEED_MORE;
        case edir::Status::invalid:return EDIR_INVALID;
        case edir::Status::unsupported:return EDIR_UNSUPPORTED;
        case edir::Status::ambiguous:return EDIR_AMBIGUOUS;
        case edir::Status::reserved:return EDIR_RESERVED;
        case edir::Status::limit:return EDIR_LIMIT;
        case edir::Status::bad_profile:return EDIR_BAD_PROFILE;
        case edir::Status::bad_operands:return EDIR_BAD_OPERANDS;
        case edir::Status::not_found:return EDIR_NOT_FOUND;
    }
    return EDIR_INVALID;
}
edir_operand_kind abi_kind(edir::OperandKind value) noexcept {
    switch(value) {
        case edir::OperandKind::reg:return EDIR_REGISTER;
        case edir::OperandKind::immediate:return EDIR_IMMEDIATE;
        case edir::OperandKind::relative:return EDIR_RELATIVE;
        case edir::OperandKind::memory_component:return EDIR_MEMORY_COMPONENT;
        case edir::OperandKind::selector:return EDIR_SELECTOR;
    }
    return EDIR_IMMEDIATE; // Unreachable for validated immutable profiles.
}
edir_operand_encoding abi_encoding(edir::OperandEncoding value) noexcept {
    switch(value) {
        case edir::OperandEncoding::bits:return EDIR_BITS;
        case edir::OperandEncoding::uleb:return EDIR_ULEB;
        case edir::OperandEncoding::sleb:return EDIR_SLEB;
    }
    return EDIR_BITS;
}
edir_availability abi_availability(edir::Availability value) noexcept {
    switch(value) {
        case edir::Availability::codec:return EDIR_CODEC;
        case edir::Availability::external:return EDIR_EXTERNAL;
        case edir::Availability::metadata_only:return EDIR_METADATA_ONLY;
    }
    return EDIR_METADATA_ONLY;
}
edir_status result(edir_error *err, edir_status code, std::string_view message={}) noexcept {
    if (err) {
        err->code=code;
        auto n=std::min(message.size(),sizeof err->message-1);
        if(n)std::memcpy(err->message,message.data(),n);
        err->message[n]='\0';
    }
    return code;
}
template<class F> edir_status boundary(edir_error *err,F&& f,edir_status exception_status=EDIR_INVALID) noexcept {
    try {return f();}
    catch(const std::bad_alloc&) {return result(err,EDIR_LIMIT,"allocation limit");}
    catch(const std::length_error& e) {return result(err,EDIR_LIMIT,e.what());}
    catch(const std::exception& e){return result(err,exception_status,e.what());}
    catch(...) {return result(err,exception_status,"unknown C++ exception");}
}
template<class T> const T *at(const std::vector<T>& vec,size_t index) noexcept {
    return index<vec.size()?&vec[index]:nullptr;
}
const char* text_at(const std::vector<std::string>& vec,size_t index) noexcept {
    auto p=at(vec,index);return p?p->c_str():nullptr;
}
const edir::Form* form_at(const edir_profile* p,size_t form) noexcept {
    return p?at(p->value.forms,form):nullptr;
}
const edir::Operand* operand_at(const edir_profile* p,size_t form,size_t operand) noexcept {
    auto f=form_at(p,form);return f?at(f->operands,operand):nullptr;
}
edir_slice slice(const edir::Slice& s) noexcept {return {s.wire_bit,s.width,s.value_bit};}
edir_status copy_bytes(const void* src,size_t size,void* out,size_t cap,size_t* required,edir_error* err) noexcept {
    if(!required||(!out&&cap))return result(err,EDIR_INVALID,"invalid buffer arguments");
    *required=size;
    if(cap<size)return result(err,EDIR_LIMIT,"insufficient output capacity");
    if(size)std::memmove(out,src,size);
    return result(err,EDIR_OK);
}
bool valid_values(const uint64_t* values,size_t count) noexcept {
    return (values||!count)&&count<=max_c_arguments;
}
edir_status publish(edir::EncodeResult r,edir_encoding** out,edir_error* err) {
    if(!r)return result(err,status(r.status),r.message);
    auto h=std::make_unique<edir_encoding>(edir_encoding{std::move(r)});
    *out=h.release();return result(err,EDIR_OK);
}
std::span<const uint8_t> as_bytes(const void* p,size_t n) noexcept {
    return n?std::span<const uint8_t>(static_cast<const uint8_t*>(p),n):std::span<const uint8_t>();
}
}
extern "C" {
uint32_t edir_abi_version(void){return EDIR_ABI_VERSION;}
const char* edir_status_string(edir_status s) {
    switch(abi_value(s)) {
        case EDIR_OK:return "ok";
        case EDIR_NEED_MORE:return "need_more";
        case EDIR_INVALID:return "invalid";
        case EDIR_UNSUPPORTED:return "unsupported";
        case EDIR_AMBIGUOUS:return "ambiguous";
        case EDIR_RESERVED:return "reserved";
        case EDIR_LIMIT:return "limit";
        case EDIR_BAD_PROFILE:return "bad_profile";
        case EDIR_BAD_OPERANDS:return "bad_operands";
        case EDIR_NOT_FOUND:return "not_found";
    }
    return "unknown_status";
}
edir_status edir_profile_load(const void* data,size_t n,edir_format format,edir_profile** out,edir_error* err) {
    return boundary(err,[&]{
        if(!out||(!data&&n))return result(err,EDIR_INVALID,"invalid profile input");
        auto input_format=abi_value(format);
        if(input_format!=EDIR_FORMAT_AUTO&&input_format!=EDIR_FORMAT_JSON&&input_format!=EDIR_FORMAT_BINARY)
            return result(err,EDIR_INVALID,"unknown input format");
        constexpr char magic[]="EDIR\r\n\x1a\n";
        if(input_format==EDIR_FORMAT_AUTO)
            input_format=n>=8&&!std::memcmp(data,magic,8)?EDIR_FORMAT_BINARY:EDIR_FORMAT_JSON;
        auto p=input_format==EDIR_FORMAT_BINARY?edir::from_binary(as_bytes(data,n)):
            edir::from_json(n?std::string_view(static_cast<const char*>(data),n):std::string_view{});
        auto h=std::make_unique<edir_profile>(edir_profile{std::move(p)});
        *out=h.release();return result(err,EDIR_OK);
    },EDIR_BAD_PROFILE);
}
edir_status edir_profile_derive(const edir_profile* base,const void* bytes,size_t n,edir_profile** out,edir_error* err) {
    return boundary(err,[&]{
        if(!base||!out||(!bytes&&n))return result(err,EDIR_INVALID,"invalid profile overlay arguments");
        auto overlay=edir::overlay_from_json(n?std::string_view(static_cast<const char*>(bytes),n):std::string_view{});
        auto profile=edir::derive_profile(base->value,overlay);
        auto h=std::make_unique<edir_profile>(edir_profile{std::move(profile)});
        *out=h.release();return result(err,EDIR_OK);
    },EDIR_BAD_PROFILE);
}
void edir_profile_free(edir_profile* p){delete p;}
edir_status edir_profile_get_info(const edir_profile* h,edir_profile_info* out) {
    if(!h||!out)return EDIR_INVALID;
    const auto& p=h->value;
    *out={p.name.c_str(),p.architecture.c_str(),p.default_mode.c_str(),p.version,
        p.byte_order==edir::ByteOrder::little?EDIR_LITTLE_ENDIAN:EDIR_BIG_ENDIAN,p.max_bytes,
        p.modes.size(),p.features.size(),p.default_features.size(),p.registers.size(),p.forms.size()};
    return EDIR_OK;
}
const char* edir_profile_mode(const edir_profile* p,size_t i) {return p?text_at(p->value.modes,i):nullptr;}
const char* edir_profile_default_feature(const edir_profile* p,size_t i) {return p?text_at(p->value.default_features,i):nullptr;}
edir_status edir_profile_feature(const edir_profile* p,size_t i,edir_feature_info* out) {
    if(!p||!out)return EDIR_INVALID;
    auto f=at(p->value.features,i);if(!f)return EDIR_NOT_FOUND;
    *out={f->name.c_str(),f->implies.size(),f->conflicts.size()};return EDIR_OK;
}
const char* edir_profile_feature_implies(const edir_profile* p,size_t f,size_t i) {
    auto q=p?at(p->value.features,f):nullptr;return q?text_at(q->implies,i):nullptr;
}
const char* edir_profile_feature_conflict(const edir_profile* p,size_t f,size_t i) {
    auto q=p?at(p->value.features,f):nullptr;return q?text_at(q->conflicts,i):nullptr;
}
edir_status edir_profile_register(const edir_profile* p,size_t i,edir_register_info* out) {
    if(!p||!out)return EDIR_INVALID;
    auto r=at(p->value.registers,i);if(!r)return EDIR_NOT_FOUND;
    *out={r->name.c_str(),r->bank.c_str(),r->encoding,r->bits,r->aliases.size()};return EDIR_OK;
}
const char* edir_profile_register_alias(const edir_profile* p,size_t r,size_t i) {
    auto q=p?at(p->value.registers,r):nullptr;return q?text_at(q->aliases,i):nullptr;
}
edir_status edir_profile_form(const edir_profile* p,size_t i,edir_form_info* out) {
    if(!p||!out)return EDIR_INVALID;
    auto f=form_at(p,i);if(!f)return EDIR_NOT_FOUND;
    *out={f->id.c_str(),f->mnemonic.c_str(),f->alias_of.c_str(),f->syntax.c_str(),f->provenance.c_str(),
        f->external_codec.c_str(),f->unavailable_reason.c_str(),abi_availability(f->availability),
        f->priority,f->canonical_rank,f->fixed.size(),edir::maximum_length(*f),f->operands.size(),
        f->modes.size(),f->requires_features.size(),f->excludes_features.size(),f->effects.size()};
    return EDIR_OK;
}
edir_status edir_profile_form_prefix(const edir_profile* p,size_t i,const uint8_t** fixed,const uint8_t** mask,size_t* size) {
    if(!p||!fixed||!mask||!size)return EDIR_INVALID;
    auto f=form_at(p,i);if(!f)return EDIR_NOT_FOUND;
    *fixed=f->fixed.data();*mask=f->mask.data();*size=f->fixed.size();return EDIR_OK;
}
const char* edir_profile_form_mode(const edir_profile* p,size_t f,size_t i) {
    auto q=form_at(p,f);return q?text_at(q->modes,i):nullptr;
}
const char* edir_profile_form_requires_feature(const edir_profile* p,size_t f,size_t i) {
    auto q=form_at(p,f);return q?text_at(q->requires_features,i):nullptr;
}
const char* edir_profile_form_excludes_feature(const edir_profile* p,size_t f,size_t i) {
    auto q=form_at(p,f);return q?text_at(q->excludes_features,i):nullptr;
}
const char* edir_profile_form_effect(const edir_profile* p,size_t f,size_t i) {
    auto q=form_at(p,f);return q?text_at(q->effects,i):nullptr;
}
edir_status edir_profile_operand(const edir_profile* p,size_t f,size_t o,edir_operand_info* out) {
    if(!p||!out)return EDIR_INVALID;
    auto q=operand_at(p,f,o);if(!q)return EDIR_NOT_FOUND;
    const auto& r=q->relocation;
    *out={q->name.c_str(),q->register_bank.c_str(),r?r->kind.c_str():nullptr,
        abi_kind(q->kind),abi_encoding(q->encoding),q->width,
        q->is_signed,q->constant.has_value(),q->scale,q->constant.value_or(0),
        q->slices.size(),q->allowed.size(),q->excluded.size(),r.has_value(),r&&r->pc_relative,
        r&&r->use_instruction_end,r?r->pc_bias:0};
    return EDIR_OK;
}
edir_status edir_profile_operand_slice(const edir_profile* p,size_t f,size_t o,size_t i,edir_slice* out) {
    if(!p||!out)return EDIR_INVALID;
    auto q=operand_at(p,f,o);auto s=q?at(q->slices,i):nullptr;if(!s)return EDIR_NOT_FOUND;
    *out=slice(*s);return EDIR_OK;
}
edir_status edir_profile_operand_allowed(const edir_profile* p,size_t f,size_t o,size_t i,uint64_t* out) {
    if(!p||!out)return EDIR_INVALID;
    auto q=operand_at(p,f,o);auto s=q?at(q->allowed,i):nullptr;if(!s)return EDIR_NOT_FOUND;
    *out=*s;return EDIR_OK;
}
edir_status edir_profile_operand_excluded(const edir_profile* p,size_t f,size_t o,size_t i,uint64_t* out) {
    if(!p||!out)return EDIR_INVALID;
    auto q=operand_at(p,f,o);auto s=q?at(q->excluded,i):nullptr;if(!s)return EDIR_NOT_FOUND;
    *out=*s;return EDIR_OK;
}
edir_status edir_profile_operand_leb_policy(const edir_profile* p,size_t f,size_t o,edir_leb_policy* out) {
    if(!p||!out)return EDIR_INVALID;
    auto q=operand_at(p,f,o);if(!q)return EDIR_NOT_FOUND;
    *out=q->leb_policy==edir::LebPolicy::padded?EDIR_LEB_PADDED:EDIR_LEB_CANONICAL;
    return EDIR_OK;
}
size_t edir_profile_length_rule_count(const edir_profile* p){return p?p->value.length_rules.size():0;}
edir_status edir_profile_length_rule(const edir_profile* p,size_t i,const uint8_t** fixed,
                                    const uint8_t** mask,size_t* prefix,uint16_t* length) {
    if(!p||!fixed||!mask||!prefix||!length)return EDIR_INVALID;
    auto q=at(p->value.length_rules,i);if(!q)return EDIR_NOT_FOUND;
    *fixed=q->fixed.data();*mask=q->mask.data();*prefix=q->fixed.size();*length=q->length;
    return EDIR_OK;
}
edir_status edir_profile_save(const edir_profile* p,edir_format format,void* buffer,size_t cap,size_t* required,edir_error* err) {
    return boundary(err,[&]{
        if(!p||!required||(!buffer&&cap))return result(err,EDIR_INVALID,"invalid serialization arguments");
        const auto output_format=abi_value(format);
        if(output_format==EDIR_FORMAT_JSON) {
            auto bytes=edir::to_json(p->value);return copy_bytes(bytes.data(),bytes.size(),buffer,cap,required,err);
        }
        if(output_format==EDIR_FORMAT_BINARY) {
            auto bytes=edir::to_binary(p->value);return copy_bytes(bytes.data(),bytes.size(),buffer,cap,required,err);
        }
        return result(err,EDIR_INVALID,"output format must be JSON or binary");
    },EDIR_BAD_PROFILE);
}
edir_status edir_codec_create(const edir_profile* p,const char* mode,const char*const* features,size_t n,int defaults,edir_codec** out,edir_error* err) {
    return boundary(err,[&]{
        if(!p||!out||(!features&&n)||(defaults!=0&&defaults!=1))return result(err,EDIR_INVALID,"invalid codec arguments");
        if(n>max_c_arguments)return result(err,EDIR_LIMIT,"feature count limit");
        edir::Context c;c.mode=mode?mode:"";c.use_defaults=defaults!=0;
        c.features.reserve(n);
        for(size_t i=0;i<n;++i){if(!features[i])return result(err,EDIR_INVALID,"null feature name");c.features.emplace_back(features[i]);}
        auto h=std::make_unique<edir_codec>(edir_codec{edir::Codec(p->value,std::move(c))});
        *out=h.release();return result(err,EDIR_OK);
    },EDIR_BAD_PROFILE);
}
void edir_codec_free(edir_codec* h){delete h;}
const char* edir_codec_mode(const edir_codec* h){return h?h->value.context().mode.c_str():nullptr;}
size_t edir_codec_feature_count(const edir_codec* h){return h?h->value.context().features.size():0;}
const char* edir_codec_feature(const edir_codec* h,size_t i){return h?text_at(h->value.context().features,i):nullptr;}
edir_status edir_encode(const edir_codec* c,const char* f,const uint64_t* v,size_t n,edir_encoding** out,edir_error* err) {
    return boundary(err,[&] {
        if(!c||!f||!out||!valid_values(v,n))return result(err,EDIR_BAD_OPERANDS,"invalid encoding arguments");
        return publish(c->value.encode(f,n?std::span<const uint64_t>(v,n):std::span<const uint64_t>()),out,err);
    },EDIR_BAD_OPERANDS);
}
edir_status edir_encode_mnemonic(const edir_codec* c,const char* f,const uint64_t* v,size_t n,edir_encoding** out,edir_error* err) {
    return boundary(err,[&] {
        if(!c||!f||!out||!valid_values(v,n))return result(err,EDIR_BAD_OPERANDS,"invalid encoding arguments");
        return publish(c->value.encode_mnemonic(f,n?std::span<const uint64_t>(v,n):std::span<const uint64_t>()),out,err);
    },EDIR_BAD_OPERANDS);
}
edir_status edir_encode_symbolic(const edir_codec* c,const char* f,const edir_binding* v,size_t n,edir_encoding** out,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!f||!out||(!v&&n)||n>max_c_arguments)return result(err,EDIR_BAD_OPERANDS,"invalid symbolic encoding arguments");
        std::vector<edir::Binding> bindings;bindings.reserve(n);
        for(size_t i=0;i<n;++i) {
            const auto kind=abi_value(v[i].kind);
            if(kind==EDIR_VALUE)bindings.emplace_back(v[i].value);
            else if(kind==EDIR_SYMBOL&&v[i].symbol&&*v[i].symbol)
                bindings.emplace_back(edir::Symbol{v[i].symbol,v[i].addend});
            else return result(err,EDIR_BAD_OPERANDS,"invalid operand binding");
        }
        return publish(c->value.encode_symbolic(f,bindings),out,err);
    },EDIR_BAD_OPERANDS);
}
edir_status edir_encode_exact(const edir_codec* c,const edir_instruction* ins,edir_encoding** out,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!ins||!out)return result(err,EDIR_INVALID,"invalid exact encoding arguments");
        return publish(c->value.encode_exact(ins->value),out,err);
    });
}
edir_status edir_encode_canonical(const edir_codec* c,const edir_instruction* ins,edir_encoding** out,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!ins||!out)return result(err,EDIR_INVALID,"invalid canonical encoding arguments");
        auto exact=c->value.encode_exact(ins->value);
        if(!exact)return result(err,status(exact.status),exact.message);
        return publish(c->value.encode(ins->value.form_id,ins->value.operands),out,err);
    });
}
edir_status edir_resolve_fixups(const edir_codec* c,const edir_encoding* e,uint64_t address,
                                const edir_symbol_address* symbols,size_t n,edir_encoding** out,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!e||!out||(!symbols&&n))return result(err,EDIR_INVALID,"invalid relocation arguments");
        if(n>max_c_arguments)return result(err,EDIR_LIMIT,"symbol count limit");
        edir::SymbolTable table;
        for(size_t i=0;i<n;++i){
            if(!symbols[i].name||!*symbols[i].name||!table.emplace(symbols[i].name,symbols[i].address).second)
                return result(err,EDIR_BAD_OPERANDS,"empty or duplicate symbol");
        }
        return publish(edir::resolve_fixups(c->value,e->value,address,table),out,err);
    },EDIR_BAD_OPERANDS);
}
void edir_encoding_free(edir_encoding* e){delete e;}
const char* edir_encoding_form_id(const edir_encoding* e){return e?e->value.form_id.c_str():nullptr;}
edir_status edir_encoding_bytes(const edir_encoding* e,void* out,size_t capacity,size_t* required,edir_error* err) {
    if(!e)return result(err,EDIR_INVALID,"null encoding");
    return copy_bytes(e->value.bytes.data(),e->value.bytes.size(),out,capacity,required,err);
}
size_t edir_encoding_fixup_count(const edir_encoding* e){return e?e->value.fixups.size():0;}
edir_status edir_encoding_fixup(const edir_encoding* e,size_t i,edir_fixup_info* out) {
    if(!e||!out)return EDIR_INVALID;
    auto f=at(e->value.fixups,i);if(!f)return EDIR_NOT_FOUND;
    *out={f->operand.c_str(),f->symbol.c_str(),f->kind.c_str(),f->addend,f->pc_bias,f->pc_relative,
          f->use_instruction_end,f->is_signed,f->width,f->scale,f->slices.size()};
    return EDIR_OK;
}
edir_status edir_encoding_fixup_slice(const edir_encoding* e,size_t f,size_t i,edir_slice* out) {
    if(!e||!out)return EDIR_INVALID;
    auto q=at(e->value.fixups,f);auto s=q?at(q->slices,i):nullptr;if(!s)return EDIR_NOT_FOUND;
    *out=slice(*s);return EDIR_OK;
}
edir_status edir_decode(const edir_codec* c,const void* bytes,size_t n,edir_instruction** out,size_t* required,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!out||(!bytes&&n))return result(err,EDIR_INVALID,"invalid decoding arguments");
        auto decoded=c->value.decode(as_bytes(bytes,n));
        if(!decoded){
            if(decoded.status==edir::Status::need_more&&required)*required=decoded.required;
            return result(err,status(decoded.status),decoded.message);
        }
        auto h=std::make_unique<edir_instruction>(edir_instruction{std::move(decoded)});
        *out=h.release();return result(err,EDIR_OK);
    });
}
void edir_instruction_free(edir_instruction* i){delete i;}
edir_status edir_instruction_get_info(const edir_instruction* i,edir_instruction_info* out) {
    if(!i||!out)return EDIR_INVALID;
    const auto& v=i->value;*out={v.form_id.c_str(),v.mnemonic.c_str(),v.operands.size(),v.consumed,v.lookahead.size()};return EDIR_OK;
}
edir_status edir_instruction_operand(const edir_instruction* i,size_t o,uint64_t* out) {
    if(!i||!out)return EDIR_INVALID;
    auto q=at(i->value.operands,o);if(!q)return EDIR_NOT_FOUND;
    *out=*q;return EDIR_OK;
}
edir_status edir_instruction_bytes(const edir_instruction* i,void* out,size_t cap,size_t* required,edir_error* err) {
    if(!i)return result(err,EDIR_INVALID,"null instruction");
    return copy_bytes(i->value.original.data(),i->value.original.size(),out,cap,required,err);
}
edir_status edir_instruction_lookahead(const edir_instruction* i,void* out,size_t cap,size_t* required,edir_error* err) {
    if(!i)return result(err,EDIR_INVALID,"null instruction");
    return copy_bytes(i->value.lookahead.data(),i->value.lookahead.size(),out,cap,required,err);
}
edir_status edir_stream_decoder_create(const edir_codec* c,size_t max_buffer,uint64_t offset,
                                      edir_stream_decoder** out,edir_error* err) {
    return boundary(err,[&]{
        if(!c||!out||max_buffer<c->value.profile().max_bytes)
            return result(err,EDIR_INVALID,"invalid decoder session arguments");
        auto h=std::make_unique<edir_stream_decoder>(c->value,max_buffer,offset);
        *out=h.release();return result(err,EDIR_OK);
    });
}
void edir_stream_decoder_free(edir_stream_decoder* d){delete d;}
edir_status edir_stream_decoder_feed(edir_stream_decoder* d,const void* bytes,size_t n,edir_error* err) {
    return boundary(err,[&]{
        if(!d||(!bytes&&n))return result(err,EDIR_INVALID,"invalid decoder feed arguments");
        auto s=status(d->value.feed(as_bytes(bytes,n)));
        return result(err,s,s==EDIR_OK?"":"decoder feed rejected");
    });
}
void edir_stream_decoder_finish(edir_stream_decoder* d){if(d)d->value.finish();}
uint64_t edir_stream_decoder_offset(const edir_stream_decoder* d){return d?d->value.offset():0;}
size_t edir_stream_decoder_buffered(const edir_stream_decoder* d){return d?d->value.buffered():0;}
edir_status edir_stream_decoder_take(edir_stream_decoder* d,edir_instruction** out,uint64_t* offset,
                                    size_t* required,int* truncated,edir_error* err) {
    return boundary(err,[&]{
        if(!d||!out)return result(err,EDIR_INVALID,"invalid decoder take arguments");
        auto peek=d->value.peek();
        const auto& decoded=peek.result();
        if(peek.end_of_stream())return result(err,EDIR_NOT_FOUND,"end of stream");
        if(!decoded){
            if(decoded.status==edir::Status::need_more){
                if(required)*required=decoded.required;
                if(truncated)*truncated=peek.truncated()?1:0;
            }
            return result(err,status(decoded.status),decoded.message);
        }
        // Allocate before consuming: an allocation failure cannot lose input.
        auto h=std::make_unique<edir_instruction>(edir_instruction{decoded});
        auto s=status(d->value.consume(peek));
        if(s!=EDIR_OK)return result(err,s,"decoder consume rejected");
        if(offset)*offset=peek.offset();
        *out=h.release();return result(err,EDIR_OK);
    });
}
edir_status edir_stream_decoder_discard(edir_stream_decoder* d,size_t n,edir_error* err) {
    return boundary(err,[&]{
        if(!d)return result(err,EDIR_INVALID,"invalid decoder");
        auto s=status(d->value.discard(n));
        return result(err,s,s==EDIR_OK?"":"decoder discard rejected");
    });
}
edir_status edir_stream_decoder_set_context(edir_stream_decoder* d,const char* mode,const char*const* features,
                                          size_t n,int defaults,edir_error* err) {
    return boundary(err,[&]{
        if(!d||(!features&&n)||(defaults!=0&&defaults!=1))
            return result(err,EDIR_INVALID,"invalid decoder context arguments");
        if(n>max_c_arguments)return result(err,EDIR_LIMIT,"feature count limit");
        edir::Context c;c.mode=mode?mode:"";c.use_defaults=defaults!=0;c.features.reserve(n);
        for(size_t i=0;i<n;++i){
            if(!features[i])return result(err,EDIR_INVALID,"null feature name");
            c.features.emplace_back(features[i]);
        }
        auto s=status(d->value.set_context(std::move(c)));
        return result(err,s,s==EDIR_OK?"":"decoder context rejected");
    });
}
} // extern "C"
