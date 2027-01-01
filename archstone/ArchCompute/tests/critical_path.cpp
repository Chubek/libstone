#include <archcompute/compute.hpp>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace archcompute;

namespace {
void check(bool condition,const char* message){
    if(!condition)throw std::runtime_error(message);
}

template<class Function>
void rejects(Function operation,const char* message){
    try{operation();}
    catch(const std::invalid_argument&){return;}
    throw std::runtime_error(message);
}

Provider simulated(const char* id,const char* domain,double ns_per_word,double transfer=0,
                   std::uint64_t ops=integer_ops,std::size_t max_words=1u<<20){
    Resource resource;
    resource.id=id;
    resource.domain=domain;
    resource.kind=AC_VIRTUAL;
    resource.access=AC_SIMULATED;
    resource.latency_ns=0;
    resource.ns_per_word=ns_per_word;
    resource.transfer_ns_per_word=transfer;
    resource.op_mask=ops;
    resource.max_words=max_words;
    return virtual_device(resource);
}

void critical_branch(){
    const auto program=parse_program("computeir 1\n"
        "input a u32 4\ninput b u32 4\n"
        "let short add a b\nlet first add a b\n"
        "let second mul first b\nlet joined xor second short\n"
        "output joined\n");
    Engine engine,reverse;
    engine.add_many({simulated("a","fast",1),simulated("aa","fast",1),simulated("b","other",1.5)});
    reverse.add_many({simulated("b","other",1.5),simulated("aa","fast",1),simulated("a","fast",1)});
    Options options;
    options.use_profiles=false;
    const auto legacy=engine.plan(program,options);
    check(legacy.tiles.front().resource=="a","v1 greedy placement changed");
    const auto plan=plan_critical_path(engine,program,options);
    const auto reordered=plan_critical_path(reverse,program,options);
    check(plan.tiles.size()==4&&reordered.tiles.size()==4,"wrong number of tiles");
    check(plan.tiles[0].resource=="b"&&plan.tiles[1].resource=="a"&&plan.tiles[2].resource=="a",
          "critical branch did not reserve the shared fast queue");
    for(std::size_t i=0;i<plan.tiles.size();++i){
        const auto& a=plan.tiles[i];
        const auto& b=reordered.tiles[i];
        check(a.node==i+2&&a.node==b.node&&a.offset==b.offset&&a.count==b.count&&
              a.resource==b.resource&&a.estimated_ns==b.estimated_ns,
              "insertion order changed the critical-path plan");
    }

    const Bindings inputs{{"a",{1,2,3,4}},{"b",{2,3,4,5}}};
    const auto result=engine.run(program,plan,inputs,options);
    check(result.outputs.at("joined").words==Words{5,10,27,36},"v1 dispatch produced incorrect results");

    options.parallel=false;
    const auto serial=plan_critical_path(engine,program,options);
    for(const auto& tile:serial.tiles)
        check(tile.resource=="a","serial placement assumed independent queues");
}

void transfer_cost(){
    const auto program=parse_program("computeir 1\ninput a u32 4\n"
        "let producer mul a a\nlet consumer add producer producer\noutput consumer\n");
    Engine engine;
    engine.add(simulated("producer","local",1,10,AC_OP_BIT(AC_MUL)));
    engine.add(simulated("remote","other",1,0,AC_OP_BIT(AC_ADD)));
    engine.add(simulated("local","local",2,0,AC_OP_BIT(AC_ADD)));
    Options options;
    options.use_profiles=false;
    check(engine.plan(program,options).tiles.back().resource=="remote",
          "fixture did not make the remote provider locally faster");
    const auto plan=plan_critical_path(engine,program,options);
    check(plan.tiles[0].estimated_ns==44,"repeated host input was charged more than once");
    check(plan.tiles[1].resource=="local"&&plan.tiles[1].estimated_ns==8,
          "cross-domain producer transfer did not drive placement");
}

void ranges_and_reduction(){
    const auto program=parse_program("computeir 1\ninput a u32 8\n"
        "let split add a a\nlet consume xor split split\nlet total sum split\noutput consume\noutput total\n");
    Engine engine;
    engine.add(simulated("a","a",1,4,integer_ops,4));
    engine.add(simulated("b","b",1,4,integer_ops,4));
    Options options;
    options.use_profiles=false;
    options.choose=[](std::size_t node,std::size_t offset,Type,Op,std::span<const PlacementCandidate> choices){
        check(choices.size()==2&&choices[0].count==4&&choices[1].count==4,"hook saw incorrect candidates");
        if(node==1)return offset/4;
        const auto best=std::min_element(choices.begin(),choices.end(),[](const auto& a,const auto& b){
            return a.score<b.score;
        });
        return static_cast<std::size_t>(best-choices.begin());
    };
    const auto plan=plan_critical_path(engine,program,options);
    check(plan.tiles.size()==6&&plan.tiles[2].resource=="a"&&plan.tiles[3].resource=="b"&&
          plan.tiles[2].estimated_ns==4&&plan.tiles[3].estimated_ns==4,
          "consumer did not prefer the domain owning each operand range");
    const auto result=engine.run(program,plan,{{"a",{1,2,3,4,5,6,7,8}}},options);
    check(result.outputs.at("consume").words==Words(8,0)&&result.outputs.at("total").words==Words{72},
          "tiling or reduction failed");
}

void partial_transfer_ranges(){
    const auto program=parse_program("computeir 1\ninput a u32 10\n"
        "let producer mul a a\nlet consumer add producer producer\noutput consumer\n");
    Engine engine;
    engine.add(simulated("local-source","local",1,2,AC_OP_BIT(AC_MUL),3));
    engine.add(simulated("remote-source","remote",1,5,AC_OP_BIT(AC_MUL),4));
    engine.add(simulated("consumer","local",1,3,AC_OP_BIT(AC_ADD),5));
    Options options;
    options.use_profiles=false;
    options.choose=[](std::size_t node,std::size_t offset,Type,Op,std::span<const PlacementCandidate>){
        return node==1&&offset==3?std::size_t{1}:std::size_t{0};
    };
    const auto plan=plan_critical_path(engine,program,options);
    check(plan.tiles.size()==5&&plan.tiles[3].count==5&&plan.tiles[4].count==5&&
          plan.tiles[3].estimated_ns==21&&plan.tiles[4].estimated_ns==21,
          "partially overlapping tiles did not charge both transfer endpoints for the remote words");
}

void proofs_profiles_and_limits(){
    const auto program=parse_program("computeir 1\ninput a u32 4\nlet b add a a\noutput b\n");
    Engine engine;
    engine.add(simulated("b","b",1));
    engine.add(simulated("a","a",1));
    Options options;
    options.tile_words=2;
    options.integer_proofs=true;
    options.synth_selection=true;
    options.use_profiles=false;
    auto plan=plan_critical_path(engine,program,options);
    check(plan.tiles.size()==2&&plan.tiles[0].resource=="a"&&plan.tiles[1].resource=="b",
          "incorrect canonical proof selection or queue timing");
    for(const auto& tile:plan.tiles)
        check(!tile.proof.empty()&&!tile.selection_proof.empty()&&tile.candidate_scores.size()==2,
              "missing placement proofs");
    engine.verify(program,plan,options);

    options.only_resource="a";
    options.tile_words=4;
    const Bindings bindings{{"a",{1,2,3,4}}};
    plan=plan_critical_path(engine,program,options);
    engine.run(program,plan,bindings,options);
    const auto& measured=engine.profiles().begin()->second;
    const auto ns=std::max(1.0,static_cast<double>(measured.elapsed_ns)/static_cast<double>(measured.words)*4);
    options.use_profiles=true;
    plan=plan_critical_path(engine,program,options);
    check(plan.tiles.size()==1&&plan.tiles.front().resource=="a"&&plan.tiles.front().estimated_ns==ns,
          "critical path did not reuse the existing profile");

    options.max_live_bytes=31;
    rejects([&]{plan_critical_path(engine,program,options);},"undersized host budget was accepted");
    options.max_live_bytes=32;
    options.only_resource="missing";
    rejects([&]{plan_critical_path(engine,program,options);},"unavailable resource was accepted");
    options.only_resource.clear();
    options.choose=[](std::size_t,std::size_t,Type,Op,std::span<const PlacementCandidate>){return 3;};
    rejects([&]{plan_critical_path(engine,program,options);},"hook plus synthesis was accepted");
    options.synth_selection=false;
    rejects([&]{plan_critical_path(engine,program,options);},"ineligible hook index was accepted");

    Engine empty;
    const auto inputs_only=parse_program("computeir 1\ninput a u32 4\noutput a\n");
    check(plan_critical_path(empty,inputs_only).tiles.empty(),"input-only graph requires a resource");
}
}

int main(){
    critical_branch();
    transfer_cost();
    ranges_and_reduction();
    partial_transfer_ranges();
    proofs_profiles_and_limits();
    std::cout<<"critical-path placement, domain queues, transfers and v1 options passed\n";
}
