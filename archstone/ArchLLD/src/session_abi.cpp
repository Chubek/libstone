#include "link_abi_internal.hpp"
#include <archlld/session.hpp>
#include <archlld/debug.hpp>
#include <set>
namespace archlld::detail {void render(LinkResult,bool,archlld_result&);}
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
static int session_link_impl(archlld_context* c,archlld_session* s,const char* name,const archlld_input* in,size_t n,const archlld_options* opt,const archlld_link_config* config,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!s||!name)throw std::runtime_error("missing session");
        auto inputs_=detail::inputs(in,n);auto o=config?extended_options(config):options(opt);bool req=config?extended_proof(config):opt?opt->proof_required!=0:true;
        auto& store=s->store;auto old=store.head(name);auto next=old;next.inputs.clear();
        // Order, entry, base, policy, and descriptor catalogue are all cache inputs.
        std::ostringstream policy;policy<<"ArchLLD-2\n"<<o.base<<' '<<o.gc_sections<<' '<<o.relocatable<<' '<<req<<' '<<o.preserve_debug<<' '<<debug_available()<<' '<<quote(o.entry)<<"\n";
        policy<<o.limits.file<<' '<<o.limits.rows<<' '<<o.limits.descriptor<<' '<<o.limits.operations<<' '<<o.limits.strings<<"\n";
        for(auto& [key,alignment]:o.section_alignment)policy<<"align "<<quote(key)<<' '<<alignment<<"\n";
        for(auto& key:o.retain_sections)policy<<"retain "<<quote(key)<<"\n";
        for(auto& key:o.section_order)policy<<"order "<<quote(key)<<"\n";
        std::vector<std::string_view> input_bytes;
        for(auto& x:inputs_)input_bytes.push_back(text(x.bytes));
        auto input_ids=store.put_many(input_bytes);
        size_t index=0;
        for(auto& x:inputs_){auto id=std::to_string(index);next.inputs["input:"+id]=input_ids[index++];policy<<id<<' '<<quote(x.name)<<"\n";}
        std::ostringstream catalog;
        for(auto& f:c->registry.formats()){auto b=archbfo::encode_bfoir(*c->registry.get(f));catalog<<quote(f)<<' '<<store.put(text(b))<<"\n";}
        next.inputs["catalog"]=store.put(catalog.str());
        next.inputs["policy"]=store.put(policy.str());
        SessionStore::invalidate(next);
        auto have=[&](std::string_view key){return next.outputs.contains(std::string(key));};
        if(have("image")&&have("report")&&have("proofs")&&have("dot")&&have("gbin")){
            auto cached=store.get_many({next.outputs.at("image").artifact,next.outputs.at("report").artifact,
                next.outputs.at("proofs").artifact,next.outputs.at("dot").artifact,next.outputs.at("gbin").artifact});
            r.bytes=bytes(cached[0]);r.report=std::move(cached[1]);r.proofs=std::move(cached[2]);r.dot=std::move(cached[3]);r.gbin=bytes(cached[4]);
            if(req&&!verify_claims(r.bytes,r.proofs))throw std::runtime_error("cached proof replay failed");
            r.report="{\"cache_hit\":true,\"revision\":"+std::to_string(old.revision)+",\"link\":"+r.report+"}";
            return;
        }
        // A cache hit is an actual parsed-object or relocated-section reuse
        // inside the native linker. Keys bind all semantic cache inputs.
        std::set<std::string> used;
        LinkCache cache;
        cache.load=[&](std::string_view digest)->std::optional<Bytes>{
            auto key="native-cache:"+std::string(digest);
            auto it=next.outputs.find(key);
            if(it==next.outputs.end())return std::nullopt;
            used.insert(key);return bytes(store.get(it->second.artifact));
        };
        cache.save=[&](std::string_view digest,const Bytes& data){
            if(data.size()>16u*1024u*1024u-256u)return; // store record ceiling
            auto key="native-cache:"+std::string(digest);
            used.insert(key);next.outputs[key]={store.put(text(data)),{}};
        };
        auto linked=incremental_link(c->registry,inputs_,o,cache);
        auto stats=linked.cache;
        for(auto it=next.outputs.begin();it!=next.outputs.end();)
            if(it->first.starts_with("analysis:")||
               (it->first.starts_with("native-cache:")&&!used.contains(it->first)))
                it=next.outputs.erase(it);
            else ++it;
        render(std::move(linked),req,r);
        auto output_ids=store.put_many({text(r.bytes),r.report,r.proofs,r.dot,text(r.gbin)});
        const char* keys[]={"image","report","proofs","dot","gbin"};
        for(size_t i=0;i<output_ids.size();++i)next.outputs[keys[i]]={output_ids[i],next.inputs};
        auto committed=store.commit(name,old.revision,std::move(next));
        r.report="{\"cache_hit\":false,\"revision\":"+std::to_string(committed.revision)+",\"reused_input_analyses\":"+std::to_string(stats.input_hits)+",\"rebuilt_input_analyses\":"+std::to_string(stats.input_misses)+",\"reused_parsed_objects\":"+std::to_string(stats.parsed_hits)+",\"rebuilt_parsed_objects\":"+std::to_string(stats.parsed_misses)+",\"reused_fragments\":"+std::to_string(stats.fragment_hits)+",\"rebuilt_fragments\":"+std::to_string(stats.fragment_misses)+",\"link\":"+r.report+"}";
    });
}
extern "C" int archlld_session_link(archlld_context* c,archlld_session* s,const char* name,const archlld_input* in,size_t n,const archlld_options* opt,archlld_result** out){
    return session_link_impl(c,s,name,in,n,opt,nullptr,out);
}
extern "C" int archlld_session_link_ex(archlld_context* c,archlld_session* s,const char* name,const archlld_input* in,size_t n,const archlld_link_config* config,archlld_result** out){
    return session_link_impl(c,s,name,in,n,nullptr,config,out);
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
