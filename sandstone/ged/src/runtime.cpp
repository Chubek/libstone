#include <ged/runtime.hpp>
#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
namespace ged {
namespace {
using Providers=std::map<std::string,std::shared_ptr<const Provider>,std::less<>>;
EncodeResult enc_error(Status s,std::string msg) { EncodeResult r;r.status=s;r.message=std::move(msg);return r; }
DecodeResult dec_error(Status s,std::string msg) { DecodeResult r;r.status=s;r.message=std::move(msg);return r; }
bool operands_valid(const Profile& p,const edir::Form& f,std::span<const std::uint64_t> v) {
    if(v.size()!=f.operands.size())return false;
    for(std::size_t i=0;i<v.size();++i) {
        const auto& o=f.operands[i];
        // External metadata may omit a wire width. Enforce all described
        // domains where a concrete descriptor is available.
        if(o.width) {std::uint64_t raw;if(!edir::pack_operand(p,o,v[i],raw))return false;}
        else if((o.constant && v[i]!=*o.constant) ||
                (!o.allowed.empty() && std::find(o.allowed.begin(),o.allowed.end(),v[i])==o.allowed.end()) ||
                std::find(o.excluded.begin(),o.excluded.end(),v[i])!=o.excluded.end())return false;
    }
    return true;
}
bool matches_prefix(const edir::Form& form,std::span<const std::uint8_t> bytes) {
    if(bytes.size()<form.fixed.size())return false;
    for(std::size_t i=0;i<form.fixed.size();++i)
        if((bytes[i]&form.mask[i])!=form.fixed[i])return false;
    return true;
}
}
struct Session::State {
    edir::Codec codec;
    std::uint64_t revision;
    Providers providers;
    std::map<std::string_view,const edir::Form*> external_forms;
    Limits limits;
    mutable std::mutex mutex;
    mutable std::map<Bytes,DecodeResult> cache;
    mutable std::deque<Bytes> fifo;
    mutable CacheStats stats;
    std::unique_ptr<std::array<DecodeResult,256>> byte_table;
    State(Profile p,Context c,std::uint64_t r,Providers ps,Limits l)
        :codec(std::move(p),std::move(c)),revision(r),providers(std::move(ps)),limits(l){
        for(const auto& form:codec.profile().forms)
            if(form.availability==edir::Availability::external)external_forms.emplace(form.id,&form);
        if(l.byte_table){
            byte_table=std::make_unique<std::array<DecodeResult,256>>();
            for(unsigned i=0;i<256;++i){const auto b=static_cast<uint8_t>(i);(*byte_table)[i]=codec.decode({&b,1});}
        }
    }
    const edir::Form* external_form(std::string_view id) const {
        auto found=external_forms.find(id);
        return found==external_forms.end()?nullptr:found->second;
    }
};
struct Runtime::State {
    struct Entry {Profile profile;std::uint64_t revision;};
    struct Key {
        std::uint64_t rev,providers;
        std::string mode;std::vector<std::string> features;bool external;
        auto operator<=>(const Key&) const=default;
    };
    Limits limits;
    mutable std::mutex mutex;
    std::uint64_t revision=0,provider_epoch=0;
    std::map<std::string,Entry,std::less<>> profiles;
    Providers providers;
    mutable std::map<Key,std::shared_ptr<Session::State>> compiled;
    explicit State(Limits l):limits(l){}
    void forget_revision(std::uint64_t retired) {
        std::erase_if(compiled,[retired](const auto& entry){return entry.first.rev==retired;});
    }
    void forget_external() {
        std::erase_if(compiled,[](const auto& entry){return entry.first.external;});
    }
    std::uint64_t install(Profile p,bool replace) {
        if(p.forms.size()>limits.max_forms)throw std::length_error("GED form limit");
        if(edir::to_json(p).size()>limits.max_profile_bytes)throw std::length_error("GED profile byte limit");
        const auto name=p.name;
        auto it=profiles.find(name);
        if(it!=profiles.end()&&!replace)throw std::invalid_argument("duplicate GED profile: "+name);
        if(it==profiles.end() && profiles.size()>=limits.profiles)throw std::length_error("GED registry limit");
        if(revision==UINT64_MAX)throw std::overflow_error("GED revision exhausted");
        const auto previous=it==profiles.end()?0:it->second.revision;
        const auto next=revision+1;
        profiles.insert_or_assign(name,Entry{std::move(p),next});
        revision=next;
        if(previous)forget_revision(previous);
        return next;
    }
};
Runtime::Runtime(Limits l):state_(std::make_shared<State>(l)) {
    if(!l.profiles||!l.compiled_contexts||!l.max_forms||!l.max_profile_bytes||
       l.max_stream_bytes<edir::max_instruction_bytes || l.decode_cache_entries>65536)
        throw std::invalid_argument("invalid GED limits");
}
const Limits& Runtime::limits() const noexcept{return state_->limits;}
std::uint64_t Runtime::install(Profile p,bool replace) {std::lock_guard lock(state_->mutex);return state_->install(std::move(p),replace);}
std::uint64_t Runtime::load(const std::filesystem::path& p,bool replace) {
    edir::SerializationLimits l;l.max_bytes=limits().max_profile_bytes;return install(edir::load_profile(p,l),replace);
}
std::uint64_t Runtime::load_json(std::string_view s,bool replace) {
    edir::SerializationLimits l;l.max_bytes=limits().max_profile_bytes;return install(edir::from_json(s,l),replace);
}
std::uint64_t Runtime::load_binary(std::span<const std::uint8_t> b,bool replace) {
    edir::SerializationLimits l;l.max_bytes=limits().max_profile_bytes;return install(edir::from_binary(b,l),replace);
}
std::uint64_t Runtime::derive(std::string_view base,const edir::ProfileOverlay& o) {
    std::lock_guard lock(state_->mutex);auto it=state_->profiles.find(base);
    if(it==state_->profiles.end())throw std::out_of_range("unknown GED base profile");
    return state_->install(edir::derive_profile(it->second.profile,o),false);
}
bool Runtime::remove(std::string_view n) {
    std::lock_guard lock(state_->mutex);auto it=state_->profiles.find(n);
    if(it==state_->profiles.end())return false;
    state_->forget_revision(it->second.revision);state_->profiles.erase(it);return true;
}
std::vector<std::string> Runtime::profiles() const {
    std::lock_guard lock(state_->mutex);std::vector<std::string> out;
    for(auto& [key,v]:state_->profiles){(void)v;out.push_back(key);}return out;
}
void Runtime::register_provider(std::string n,std::shared_ptr<const Provider> p) {
    if(n.empty()||!p)throw std::invalid_argument("invalid GED provider");
    std::lock_guard lock(state_->mutex);
    if(state_->provider_epoch==UINT64_MAX)throw std::overflow_error("GED provider epoch exhausted");
    if(!state_->providers.emplace(std::move(n),std::move(p)).second)throw std::invalid_argument("duplicate GED provider");
    ++state_->provider_epoch;state_->forget_external();
}
bool Runtime::unregister_provider(std::string_view n) {
    std::lock_guard lock(state_->mutex);auto it=state_->providers.find(n);
    if(it==state_->providers.end())return false;
    if(state_->provider_epoch==UINT64_MAX)throw std::overflow_error("GED provider epoch exhausted");
    state_->providers.erase(it);++state_->provider_epoch;state_->forget_external();return true;
}
Session Runtime::open(std::string_view n,Context c,bool external) const {
    std::lock_guard lock(state_->mutex);auto it=state_->profiles.find(n);
    if(it==state_->profiles.end())throw std::out_of_range("unknown GED profile");
    std::string error;auto resolved=edir::resolve_context(it->second.profile,c,&error);
    if(!resolved)throw std::invalid_argument(error);
    State::Key k{it->second.revision,external?state_->provider_epoch:0,resolved->mode,resolved->features,external};
    if(auto found=state_->compiled.find(k);found!=state_->compiled.end())return Session(found->second);
    auto session=std::make_shared<Session::State>(it->second.profile,*resolved,it->second.revision,
                                                external?state_->providers:Providers{},limits());
    if(state_->compiled.size()>=limits().compiled_contexts)state_->compiled.erase(state_->compiled.begin());
    state_->compiled.emplace(std::move(k),session);return Session(std::move(session));
}
Session::Session(std::shared_ptr<State> s):state_(std::move(s)){}
const Profile& Session::profile() const noexcept{return codec().profile();}
const Context& Session::context() const noexcept{return codec().context();}
std::uint64_t Session::revision() const noexcept{return state_->revision;}
const edir::Codec& Session::codec() const noexcept{return state_->codec;}
EncodeResult Session::encode(std::string_view id,std::span<const std::uint64_t> values) const {
    const auto* f=state_->external_form(id);
    if(!f)return codec().encode(id,values);
    if(!edir::active(*f,context()))return enc_error(Status::unsupported,"inactive external form");
    auto provider=state_->providers.find(f->external_codec);
    if(provider==state_->providers.end())return enc_error(Status::unsupported,"external provider unavailable");
    if(!operands_valid(profile(),*f,values))return enc_error(Status::bad_operands,"external operand mismatch");
    try {
        auto r=provider->second->encode(profile(),context(),*f,values);
        if(!r)return enc_error(r.status,r.message);
        if(r.form_id!=id||r.bytes.empty()||r.bytes.size()>profile().max_bytes||!r.fixups.empty()||
           !matches_prefix(*f,r.bytes))
            return enc_error(Status::invalid,"external provider violated encode contract");
        return r;
    } catch(...) {return enc_error(Status::invalid,"external provider threw");}
}
DecodeResult Session::decode_external(std::string_view id,std::span<const std::uint8_t> input) const {
    const auto* f=state_->external_form(id);
    if(!f||!edir::active(*f,context()))
        return dec_error(Status::unsupported,"external form unavailable");
    auto provider=state_->providers.find(f->external_codec);
    if(provider==state_->providers.end())return dec_error(Status::unsupported,"external provider unavailable");
    try {
        auto bytes=input.first(std::min(input.size(),std::size_t(profile().max_bytes)));
        auto r=provider->second->decode(profile(),context(),*f,bytes);
        if(!r) {
            if(r.status==Status::need_more && r.required>bytes.size() && r.required<=profile().max_bytes) {
                auto failure=dec_error(r.status,r.message);failure.required=r.required;return failure;
            }
            return dec_error(r.status==Status::need_more?Status::invalid:r.status,r.message);
        }
        if(r.form_id!=id||r.mnemonic!=f->mnemonic||r.consumed==0||r.consumed>bytes.size()||
           r.original.size()!=r.consumed||!r.lookahead.empty()||
           !std::equal(r.original.begin(),r.original.end(),bytes.begin())||
           !matches_prefix(*f,r.original)||
           !operands_valid(profile(),*f,r.operands))
            return dec_error(Status::invalid,"external provider violated decode contract");
        return r;
    }catch(...){return dec_error(Status::invalid,"external provider threw");}
}
EncodeResult Session::encode_mnemonic(std::string_view m,std::span<const std::uint64_t> v) const {return codec().encode_mnemonic(m,v);}
EncodeResult Session::encode_symbolic(std::string_view id,std::span<const Binding> v) const {return codec().encode_symbolic(id,v);}
DecodeResult Session::decode(std::span<const std::uint8_t> v) const {
    if(state_->byte_table&&v.size()==1){
        {std::lock_guard lock(state_->mutex);++state_->stats.table_hits;}
        return (*state_->byte_table)[v[0]];
    }
    auto cap=state_->limits.decode_cache_entries;
    if(!cap||v.size()>profile().max_bytes)return codec().decode(v);
    Bytes key(v.begin(),v.end());
    {std::lock_guard lock(state_->mutex);auto it=state_->cache.find(key);
     if(it!=state_->cache.end()){++state_->stats.hits;return it->second;}++state_->stats.misses;}
    auto r=codec().decode(v);
    if(r) {
        std::lock_guard lock(state_->mutex);
        if(!state_->cache.contains(key)){
            if(state_->cache.size()>=cap){state_->cache.erase(state_->fifo.front());state_->fifo.pop_front();++state_->stats.evictions;}
            state_->fifo.push_back(key);try {state_->cache.emplace(key,r);}catch(...){state_->fifo.pop_back();throw;}
        }
    }
    return r;
}
EncodeResult Session::exact(const DecodeResult& r) const {return codec().encode_exact(r);}
EncodeResult Session::canonical(const DecodeResult& r) const {
    auto checked=exact(r);if(!checked)return checked;return codec().encode(r.form_id,r.operands);
}
EncodeResult Session::relocate(const EncodeResult& r,std::span<const Binding> v,std::uint64_t a,const edir::SymbolResolver& resolve) const {
    return edir::resolve_fixups(codec(),r,v,a,resolve);
}
std::unique_ptr<edir::StreamDecoder> Session::decoder(std::uint64_t offset) const {return std::make_unique<edir::StreamDecoder>(codec(),state_->limits.max_stream_bytes,offset);}
std::unique_ptr<edir::StreamEncoder> Session::encoder(std::uint64_t offset) const {return std::make_unique<edir::StreamEncoder>(codec(),state_->limits.max_stream_bytes,offset);}
CacheStats Session::cache_stats() const {std::lock_guard lock(state_->mutex);auto r=state_->stats;r.entries=state_->cache.size();return r;}
}
