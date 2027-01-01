#include <archcompute/compute.hpp>
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>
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
    auto device=parse_device_description(
        "computeml 2\nid example\nbus pci\ncoherence noncoherent\nfirmware fw1\n"
        "power managed\nreset function\ndma_alignment 64\ndma_max_bytes 4096\n"
        "events true\ninterrupts false\nregister control 0 256 4\n"
        "register doorbell 256 4 4\npacket submit 64 16\nqueue main control submit 32\n");
    auto roundtrip=parse_device_description(describe_device(device));
    check(roundtrip.id=="example"&&roundtrip.registers.size()==2&&roundtrip.queues[0].packet=="submit");
    check(e.resource_count()==2); // Description never registers or opens a device.
    auto invalid=device;invalid.registers[1].offset=252;rejects([&]{validate_device_description(invalid);});
    invalid=device;invalid.registers[0].offset=UINT64_MAX-3;rejects([&]{validate_device_description(invalid);});
    invalid=device;invalid.queues[0].packet="missing";rejects([&]{validate_device_description(invalid);});
    invalid=device;invalid.dma_alignment=3;rejects([&]{validate_device_description(invalid);});
    invalid=device;invalid.dma_alignment=0;invalid.dma_max_bytes=0;validate_device_description(invalid);
    rejects([&]{parse_device_description(describe_device(device)+"events true\n");});
    rejects([&]{parse_device_description(describe_device(device)+"packet submit 16 4\n");});
    rejects([&]{parse_device_description(describe_device(device)+"queue bad control submit 0\n");});
    rejects([&]{parse_device_description(describe_device(device)+"unknown_field x\n");});
    invalid=device;invalid.packets[0].size=65;rejects([&]{validate_device_description(invalid);});
    rejects([&]{parse_device_description(describe_resource(r));});
    rejects([&]{parse_resource(describe_device(device));});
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
    // The global certificate covers dependency indices, ordered complete tile
    // partitions and the conservative sum of host graph buffers.
    Options dag;dag.tile_words=128;dag.use_profiles=false;dag.synth_selection=true;
    auto dp=e.plan(p,dag);auto dag_proof=certify_dag_constraints(p,dp,dag.max_live_bytes);check(!dag_proof.empty());
    check(verify_dag_constraints(p,dp,dag.max_live_bytes,dag_proof));
    auto dp2=e.plan(p,dag);check(dp.tiles.size()==dp2.tiles.size());
    for(std::size_t k=0;k<dp.tiles.size();++k)check(dp.tiles[k].resource==dp2.tiles[k].resource&&dp.tiles[k].count==dp2.tiles[k].count);
    check(e.run(p,dp,b,dag).outputs.at("d").words==result.outputs.at("d").words);
    auto dbad=dp;dbad.tiles[0].count--;check(!verify_dag_constraints(p,dbad,dag.max_live_bytes,dag_proof));
    auto corrupt=dag_proof;corrupt[0]='!';check(!verify_dag_constraints(p,dp,dag.max_live_bytes,corrupt));
    check(!verify_dag_constraints(p,dp,1,dag_proof));
    auto pbad=p;pbad.nodes[2].left=2;check(!verify_dag_constraints(pbad,dp,dag.max_live_bytes,dag_proof));
    pbad=p;pbad.nodes[2].left=1;check(!verify_dag_constraints(pbad,dp,dag.max_live_bytes,dag_proof));
    Engine mc;mc.add(parallel_cpu(4));
    auto mp=parse_program("computeir 1\ninput a u32 65537\ninput b u32 65537\nlet c mul a b\nlet total sum c\noutput total\n");
    Options mo;mo.tile_words=65537;
    auto mr=mc.run(mp,mc.plan(mp,mo),{{"a",Words(65537,7)},{"b",Words(65537,13)}},mo);
    check(mr.outputs.at("total").words[0]==65537u*91u);
    // Copies share persistent workers; simultaneous dispatches must not share
    // reduction scratch space or return before their own work has completed.
    auto shared=parallel_cpu(4);auto copied=shared;
    std::vector<std::future<bool>> cpu_tasks;
    for(unsigned task=0;task<8;++task)cpu_tasks.push_back(std::async(std::launch::async,[copied,task]{
        Words a(32771),b(a.size()),out(a.size());
        for(std::size_t i=0;i<a.size();++i){a[i]=Word(i+task);b[i]=Word(i*3+1);}
        for(unsigned repeat=0;repeat<6;++repeat){
            copied.execute(AC_U32,AC_ADD,a,b,out);
            Word expected=0;
            for(std::size_t i=0;i<a.size();++i){if(out[i]!=a[i]+b[i])return false;expected+=a[i];}
            Word sum=0;copied.execute(AC_U32,AC_SUM,a,{},std::span<Word>(&sum,1));
            if(sum!=expected)return false;
        }
        return true;
    }));
    for(auto& task:cpu_tasks)check(task.get());
    rejects([&]{Words a(1),out(1);shared.execute(AC_U32,AC_ADD,a,{},out);});
    rejects([&]{(void)parallel_cpu(65);});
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
    for(auto& dev:devs){Engine ce;auto res=dev.resource;
        // Reuse and grow the same provider's buffers, including aliased output.
        for(auto n:{1u,31u,7u,67u,3u,67u}){
            if(n>res.max_words)continue;
            Words a(n),b(n);for(unsigned k=0;k<n;++k){a[k]=rng();b[k]=rng();}
            auto expected=a;for(unsigned k=0;k<n;++k)expected[k]+=b[k];
            dev.execute(AC_U32,AC_ADD,a,b,a);check(a==expected);
        }
        std::atomic<bool> concurrent_ok{true};std::vector<std::thread> threads;
        for(unsigned j=0;j<4;++j)threads.emplace_back([&,j]{
            try{
                for(unsigned n=1;n<=16&&n<=res.max_words;++n){
                    Words a(n,j+1),b(n,n),out(n);
                    dev.execute(AC_U32,AC_MUL,a,b,out);
                    if(!std::all_of(out.begin(),out.end(),[&](Word x){return x==(j+1)*n;}))concurrent_ok=false;
                }
            }catch(...){concurrent_ok=false;}
        });
        for(auto& thread:threads)thread.join();
        check(concurrent_ok);
        Words one(1,1),out(1);
        rejects([&]{dev.execute(AC_U32,AC_SUM,one,one,out);});
        rejects([&]{dev.execute(AC_U32,AC_ADD,one,Words{},out);});
        if(!(res.type_mask&AC_TYPE_BIT(AC_F32)))rejects([&]{dev.execute(AC_F32,AC_ADD,one,one,out);});
        ce.add(std::move(dev));Options co;co.only_resource=res.id;co.tile_words=31;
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
