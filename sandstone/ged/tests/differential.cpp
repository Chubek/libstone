#include <ged/GED.hpp>
#include <ged/ged.h>
#include <cassert>
#include <iostream>
#include <random>
#include <cstring>
static bool same(const edir::DecodeResult& a,const edir::DecodeResult& b){
    return a.status==b.status&&a.form_id==b.form_id&&a.mnemonic==b.mnemonic&&a.message==b.message&&
           a.operands==b.operands&&a.original==b.original&&a.lookahead==b.lookahead&&
           a.required==b.required&&a.consumed==b.consumed;
}
struct User {int released=0;};
static ged_status encode(void*,const char*,const char*,const char*const*,size_t,const char*,const uint64_t* args,size_t n,uint8_t* out,size_t cap,size_t* used){
    if(n!=1||cap<2)return GED_BAD_OPERANDS;
    out[0]=0xfa;out[1]=uint8_t(args[0]);*used=2;return GED_OK;
}
static ged_status decode(void*,const char*,const char*,const char*const*,size_t,const char*,const uint8_t* in,size_t n,uint64_t* out,size_t cap,size_t* used,size_t* required){
    if(n<2){*required=2;return GED_NEED_MORE;}
    if(in[0]!=0xfa||cap!=1)return GED_INVALID;
    out[0]=in[1];*used=2;return GED_OK;
}
int main(){
    std::mt19937 rng(0x474544);unsigned comparisons=0;
    for(const auto& name:edir::reference_profiles()){
        auto p=edir::reference_profile(name);ged::Limits l;l.decode_cache_entries=16;l.byte_table=true;
        ged::Runtime r(l);r.install(p);auto session=r.open(p.name);
        edir::Codec oracle(p);
        for(unsigned b=0;b<256;b++){
            const uint8_t x=uint8_t(b);assert(same(session.decode({&x,1}),oracle.decode({&x,1})));++comparisons;
        }
        assert(session.cache_stats().table_hits==256);
        for(unsigned j=0;j<4096;j++){
            edir::Bytes bytes(rng()%(p.max_bytes+2));for(auto& b:bytes)b=uint8_t(rng());
            auto d=oracle.decode(bytes);assert(same(session.decode(bytes),d));assert(same(session.decode(bytes),d));comparisons+=2;
        }
        assert(session.cache_stats().entries<=16);
        // JSON/binary identity and independent snapshot after registry mutation.
        auto raw=edir::to_binary(p);assert(r.load_binary(raw,true)>session.revision());
        auto round=r.open(p.name);assert(round.profile()==p);
        assert(r.remove(p.name)&&session.profile()==p);
    }
    // C provider contract, including lifetime after runtime destruction.
    edir::Profile q;q.name="c-provider";q.architecture="custom";q.max_bytes=2;
    edir::Form f;f.id="external";f.mnemonic="ext";f.availability=edir::Availability::external;f.external_codec="c";f.unavailable_reason="provider";
    edir::Operand op;op.name="x";op.width=8;f.operands.push_back(op);q.forms.push_back(f);
    auto json=edir::to_json(q);ged_error error;auto r=ged_runtime_create(nullptr,&error);assert(r);
    assert(ged_load_json(r,json.data(),json.size(),0,nullptr,&error)==GED_OK);
    User user;ged_provider_v1 provider{sizeof(provider),GED_ABI_VERSION,&user,encode,decode,[](void* u){++static_cast<User*>(u)->released;}};
    assert(ged_register_provider(r,"c",&provider,&error)==GED_OK);
    assert(ged_register_provider(r,"c",&provider,&error)!=GED_OK&&user.released==0);
    ged_context c;ged_context_init(&c);c.allow_external=1;
    auto session=ged_open(r,q.name.c_str(),&c,&error);assert(session);
    assert(ged_unregister_provider(r,"c",&error)==GED_OK&&user.released==0);ged_runtime_destroy(r);
    uint64_t value=42;auto a=ged_encode(session,"external",&value,1,&error);assert(ged_result_status(a)==GED_OK);
    size_t n;auto bytes=ged_result_bytes(a,&n);auto d=ged_decode_external(session,"external",bytes,n,&error);
    assert(ged_result_status(d)==GED_OK&&ged_result_operands(d,&n)[0]==42&&n==1);
    ged_result_destroy(a);ged_result_destroy(d);ged_session_destroy(session);assert(user.released==1);
    std::cout<<comparisons<<" accelerated/cache results compared field-by-field with EDIR\n";
}
