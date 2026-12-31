#include <archcompute/compute.hpp>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
using namespace archcompute;
namespace {
std::size_t checks=0;
void check(bool v){++checks;if(!v)throw std::runtime_error("check failed: "+std::to_string(checks));}
template<class F> void rejects(F f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}check(rejected);}
std::string program(std::size_t n,std::string op, std::string type="u32"){
    return "computeir 1\ninput a "+type+" "+std::to_string(n)+"\ninput b "+type+" "+std::to_string(n)+"\nlet c "+op+" a b\noutput c\n";
}
}
int main(){
    Engine e;e.add(scalar_cpu());e.add(simd_cpu());check(e.resource_count()==2);
    auto r=e.resource(1);auto parsed=parse_resource(describe_resource(r));check(parsed.id==r.id&&parsed.type_mask==r.type_mask&&parsed.memory_bytes==r.memory_bytes);
    rejects([&]{e.add(simd_cpu());});rejects([&]{parse_resource("computeml 1\nid fake\n");});
    rejects([&]{parse_program("computeir 1\ninput a u32 1\nlet b add a y\noutput b\n");});
    rejects([&]{parse_program("computeir 1\ninput a f32 2\nlet b sum a\noutput b\n");});
    rejects([&]{parse_program("computeir 1\ninput a u32 2\ninput b u32 3\nlet c mul a b\noutput c\n");});
    rejects([&]{parse_program("computeir 1\ninput a u32 0\noutput a\n");});
    std::mt19937 rng(1731);
    for(auto count:{1u,3u,4u,7u,19u,257u,1025u}){
        Bindings b{{"a",Words(count)},{"b",Words(count)}};
        for(auto& [name,a]:b){(void)name;for(auto& x:a)x=rng();}
        for(auto op:{"add","sub","mul","and","or","xor","min","max"}){
            auto p=parse_program(program(count,op));Options o;o.tile_words=17;o.only_resource="cpu.scalar";
            auto s=e.run(p,e.plan(p,o),b,o);o.only_resource="cpu.simd";
            auto z=e.run(p,e.plan(p,o),b,o);
            for(size_t i=0;i<count;++i){auto a=b["a"][i],c=b["b"][i];Word expected=0;
                switch(p.nodes.back().op){case AC_ADD:expected=a+c;break;case AC_SUB:expected=a-c;break;case AC_MUL:expected=a*c;break;case AC_AND:expected=a&c;break;case AC_OR:expected=a|c;break;case AC_XOR:expected=a^c;break;case AC_MIN:expected=std::min(a,c);break;case AC_MAX:expected=std::max(a,c);break;default:break;}
                check(s.outputs.at("c").words[i]==expected);check(z.outputs.at("c").words[i]==expected);}
        }
    }
    for(auto op:{"add","sub","mul"}){
        auto p=parse_program(program(31,op,"f32"));Bindings b{{"a",Words(31)},{"b",Words(31)}};
        for(unsigned i=0;i<31;++i){b["a"][i]=std::bit_cast<Word>(float(i)*.25f);b["b"][i]=std::bit_cast<Word>(1.5f);}
        Options o;o.only_resource="cpu.simd";auto res=e.run(p,e.plan(p,o),b,o);
        for(unsigned i=0;i<31;++i){auto a=std::bit_cast<float>(b["a"][i]);float v=std::string_view(op)=="add"?a+1.5f:std::string_view(op)=="sub"?a-1.5f:a*1.5f;check(res.outputs.at("c").words[i]==std::bit_cast<Word>(v));}
    }
    auto p=parse_program("computeir 1\ninput a u32 256\ninput b u32 256\nlet c mul a b\nlet d sum c\noutput d\noutput c\n");
    check(p.dot().find("digraph")!=std::string::npos);
#ifdef __linux__
    rejects([&]{(void)kernel_device(scalar_cpu().resource,"/dev/null");});
#endif
    Bindings b{{"a",Words(256,UINT32_MAX)},{"b",Words(256,2)}};
    auto v=scalar_cpu().resource;v.id="virtual.peer";v.domain="virtual.peer";v.max_words=32;v.ns_per_word=1;v.latency_ns=50;
    e.add(virtual_device(v));Options o;o.tile_words=32;o.use_profiles=false;o.integer_proofs=true;
    auto pl=e.plan(p,o);check(pl.tiles.size()==16);std::set<std::string> used;for(auto& t:pl.tiles){used.insert(t.resource);check(!t.proof.empty());}check(used.size()>=2);
    auto result=e.run(p,pl,b,o);check(result.outputs.at("d").words[0]==Word(256)*Word(UINT32_MAX-1));check(result.samples.size()==16);
    auto bad=pl;bad.tiles[0].offset=1;rejects([&]{e.verify(p,bad,o);});
    bad=pl;bad.tiles[0].proof[0]='!';rejects([&]{e.verify(p,bad,o);});
    bad=pl;bad.tiles.pop_back();rejects([&]{e.verify(p,bad,o);});
    bad=pl;bad.tiles[0].resource="missing";rejects([&]{e.verify(p,bad,o);});
    Options tiny=o;tiny.max_live_bytes=64;rejects([&]{e.plan(p,tiny);});
    auto missing=b;missing.erase("a");rejects([&]{e.run(p,pl,missing,o);});
    check(verify_tile(0,32,256,32,certify_tile(0,32,256,32)));check(!verify_tile(1,32,256,32,certify_tile(0,32,256,32)));
    std::vector<std::uint64_t> scores{51,70,19,19,125};
    auto choice=synthesize_minimum(scores);check(choice.minimum==19&&verify_minimum(scores,choice));
    auto altered=scores;altered.push_back(1);check(!verify_minimum(altered,choice));
    choice.minimum=51;check(!verify_minimum(scores,choice));
    Options so=o;so.synth_selection=true;auto sp=e.plan(p,so);
    check(!sp.tiles.front().selection_proof.empty());
    auto sr=e.run(p,sp,b,so);check(sr.outputs.at("d").words==result.outputs.at("d").words);
    auto tampered=sp;tampered.tiles[0].candidate_scores.pop_back();rejects([&]{e.verify(p,tampered,so);});
    Engine mc;mc.add(parallel_cpu(4));
    auto mp=parse_program("computeir 1\ninput a u32 65537\ninput b u32 65537\nlet c mul a b\nlet total sum c\noutput total\n");
    Options mo;mo.tile_words=65537;
    auto mr=mc.run(mp,mc.plan(mp,mo),{{"a",Words(65537,7)},{"b",Words(65537,13)}},mo);
    check(mr.outputs.at("total").words[0]==65537u*91u);
    Options badpolicy;badpolicy.choose=[](std::size_t,std::size_t,Type,Op,std::span<const PlacementCandidate> c){return c.size();};
    rejects([&]{e.plan(p,badpolicy);});
    badpolicy.synth_selection=true;rejects([&]{e.plan(p,badpolicy);});
    Engine broken;auto br=scalar_cpu().resource;br.id="broken";br.domain="broken";
    broken.add({br,[](Type,Op,std::span<const Word>,std::span<const Word>,std::span<Word>){throw std::runtime_error("device failure");}});
    auto bp=broken.plan(p);rejects([&]{broken.run(p,bp,b);});check(broken.profiles().empty());
    auto folder=std::filesystem::temp_directory_path()/("ac-profile-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    e.save_profiles(folder.string());Engine e2;e2.load_profiles(folder.string());check(e2.profiles().size()==e.profiles().size());
    for(auto& [k,x]:e.profiles())check(e2.profiles().at(k).words==x.words);
    std::filesystem::remove_all(folder);
    // Actual runtime enumeration. Any advertised device must execute correctly;
    // absent devices are honestly reported, not emulated as GPUs.
    auto devs=opencl_devices();std::size_t tested=0;
    for(auto& dev:devs){Engine ce;auto res=dev.resource;ce.add(std::move(dev));Options co;co.only_resource=res.id;co.tile_words=31;
        unsigned sequence=0;for(auto op:{"add","sub","mul","and","or","xor","min","max","add","sub","mul"}){
            // Exercise full advertised integer and binary32 elementwise profiles.
            bool fp=(sequence++>=8);
            auto cp=parse_program(program(67,op,fp?"f32":"u32"));auto type=cp.nodes.back().type;
            if(!supports(res,type,cp.nodes.back().op))continue;
            Bindings cb{{"a",Words(67)},{"b",Words(67)}};
            for(unsigned k=0;k<67;++k){
                cb["a"][k]=fp?std::bit_cast<Word>(float(k)*0.25f):rng();
                cb["b"][k]=fp?std::bit_cast<Word>(1.5f):rng();
            }
            auto got=ce.run(cp,ce.plan(cp,co),cb,co);
            Options scalar;scalar.only_resource="cpu.scalar";
            auto reference=e.run(cp,e.plan(cp,scalar),cb,scalar);
            for(size_t k=0;k<67;++k)check(got.outputs.at("c").words[k]==reference.outputs.at("c").words[k]);
        }++tested;}
    if(std::getenv("ARCHCOMPUTE_REQUIRE_OPENCL"))check(tested>0);
    std::cout<<checks<<" checks; actual OpenCL devices executed: "<<tested<<" (SDK "<<opencl_available()<<")\n";
}
