#include "link_abi_internal.hpp"
#include <archlld/session.hpp>
using namespace archlld;
using namespace archlld::detail;
struct archlld_session {SessionStore store;};
static std::string_view text(const archbfo::Bytes& b){return b.empty()?std::string_view{}:std::string_view(reinterpret_cast<const char*>(b.data()),b.size());}
static archbfo::Bytes bytes(const std::string& s){return archbfo::Bytes(s.begin(),s.end());}
extern "C" int archlld_session_open(archlld_context* c,const char* dir,archlld_session** out){
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!dir||!out)throw std::runtime_error("missing session directory");*out=new archlld_session{SessionStore(dir)};});
}
extern "C" void archlld_session_close(archlld_session* s){delete s;}
extern "C" int archlld_session_link(archlld_context* c,archlld_session* s,const char* name,const archlld_input* in,size_t n,const archlld_options* opt,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!s||!name)throw std::runtime_error("missing session");
        auto inputs_=detail::inputs(in,n);auto o=options(opt);bool req=opt?opt->proof_required!=0:true;
        auto& store=s->store;auto old=store.head(name);auto next=old;next.inputs.clear();
        // Order, entry, base, policy, and descriptor catalogue are all cache inputs.
        std::ostringstream policy;policy<<"ArchLLD-1\n"<<o.base<<' '<<o.gc_sections<<' '<<o.relocatable<<' '<<req<<' '<<quote(o.entry)<<"\n";
        size_t index=0;
        for(auto& x:inputs_){auto id=std::to_string(index++);next.inputs["input:"+id]=store.put(text(x.bytes));policy<<id<<' '<<quote(x.name)<<"\n";}
        std::ostringstream catalog;
        for(auto& f:c->registry.formats()){auto b=archbfo::encode_bfoir(*c->registry.get(f));catalog<<quote(f)<<' '<<store.put(text(b))<<"\n";}
        next.inputs["catalog"]=store.put(catalog.str());
        next.inputs["policy"]=store.put(policy.str());
        SessionStore::invalidate(next);
        auto have=[&](std::string_view key){return next.outputs.contains(std::string(key));};
        auto read=[&](const std::string& key){return store.get(next.outputs.at(key).artifact);};
        if(have("image")&&have("report")&&have("proofs")&&have("dot")&&have("gbin")){
            r.bytes=bytes(read("image"));r.report=read("report");r.proofs=read("proofs");r.dot=read("dot");r.gbin=bytes(read("gbin"));
            if(req&&!verify_claims(r.bytes,r.proofs))throw std::runtime_error("cached proof replay failed");
            r.report="{\"cache_hit\":true,\"revision\":"+std::to_string(old.revision)+",\"link\":"+r.report+"}";
            return;
        }
        // Inspect only changed objects. These persistent analyses remain available
        // independently of the final image and are valid across layout policy changes.
        size_t reused=0, rebuilt=0;
        for(size_t j=0;j<inputs_.size();++j){
            auto ordinal=std::to_string(j),key="analysis:"+ordinal,input_key="input:"+ordinal;
            if(have(key)){++reused;continue;}
            auto& x=inputs_[j];archlld_input raw{x.name.c_str(),x.bytes.data(),x.bytes.size()};
            archlld_result* view=nullptr;
            if(archlld_inspect(c,&raw,nullptr,&view))throw std::runtime_error(c->error);
            std::unique_ptr<archlld_result,decltype(&archlld_result_free)> inspected(view,archlld_result_free);
            next.outputs[key]={store.put(inspected->report),{{input_key,next.inputs.at(input_key)},{"catalog",next.inputs.at("catalog")}}};
            ++rebuilt;
        }
        build(*c,inputs_,o,req,r);
        auto save=[&](std::string key,std::string_view value){next.outputs[std::move(key)]={store.put(value),next.inputs};};
        save("image",text(r.bytes));save("report",r.report);save("proofs",r.proofs);save("dot",r.dot);save("gbin",text(r.gbin));
        auto committed=store.commit(name,old.revision,std::move(next));
        r.report="{\"cache_hit\":false,\"revision\":"+std::to_string(committed.revision)+",\"reused_input_analyses\":"+std::to_string(reused)+",\"rebuilt_input_analyses\":"+std::to_string(rebuilt)+",\"link\":"+r.report+"}";
    });
}
extern "C" int archlld_session_fork(archlld_context* c,archlld_session* s,const char* name,uint64_t rev){
    return invoke(c,[&]{if(!s||!name)throw std::runtime_error("missing session");s->store.fork(name,rev);});
}
extern "C" int archlld_session_restore(archlld_context* c,archlld_session* s,const char* name,uint64_t expected,uint64_t rev){
    return invoke(c,[&]{if(!s||!name)throw std::runtime_error("missing session");s->store.restore(name,expected,rev);});
}
extern "C" int archlld_session_history(archlld_context* c,archlld_session* s,const char* name,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!s||!name)throw std::runtime_error("missing session");
        std::ostringstream o;o<<"[";bool comma=false;
        for(auto& snap:s->store.history(name)){if(comma)o<<',';comma=true;o<<"{\"revision\":"<<snap.revision<<",\"parent\":"<<snap.parent<<",\"source\":"<<snap.source<<",\"operation\":"<<quote(snap.operation)<<",\"inputs\":"<<snap.inputs.size()<<",\"outputs\":"<<snap.outputs.size()<<"}";}
        o<<"]";r.report=o.str();
    });
}

extern "C" int archlld_session_compare(archlld_context* c,archlld_session* s,uint64_t a,uint64_t b,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!s)throw std::runtime_error("missing session store");
        auto delta=SessionStore::compare(s->store.snapshot(a),s->store.snapshot(b));std::ostringstream o;
        auto list=[&](const std::vector<std::string>& values){o<<'[';bool comma=false;for(auto& x:values){if(comma)o<<',';comma=true;o<<quote(x);}o<<']';};
        o<<"{\"inputs\":";list(delta.inputs);o<<",\"outputs\":";list(delta.outputs);o<<'}';r.report=o.str();
    });
}
