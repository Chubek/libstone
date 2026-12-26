#include <capsule/reference.hpp>
#include <filesystem>
#include <iostream>
#include <thread>
#include <cstdlib>
#include <unistd.h>
#include <fstream>
using namespace capsule;
#define CHECK(x) do {if(!(x))throw Error(std::string("check failed at line ")+std::to_string(__LINE__)+": " #x);}while(false)
template<class F> void rejects(F f){bool rejected=false;try{f();}catch(const std::exception&){rejected=true;}CHECK(rejected);}
int main(){char temp[]="/tmp/capsule-test-XXXXXX";if(!::mkdtemp(temp))return 1;struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{temp};try{
    CHECK(hash("")=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");CHECK(hash("abc")=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");Store a(cleanup.p/"a"), b(cleanup.p/"b");
    auto binary=a.put(std::string_view("a\0b",3));CHECK(a.get(binary)==std::string("a\0b",3));rejects([&]{a.get("../escape");});
    auto exe=a.put("test-host-binary-identity");auto reg=reference::registry(a,exe);auto r=reference::recipe(a,"rpn1 32 1\nx0 2 3 add mul 0 add\n",exe);auto encoded=encode(r);CHECK(decode_recipe(encoded)==r);rejects([&]{decode_recipe(encoded+"x");});
    auto e=run(a,reg,r);auto m=e.manifest;CHECK(m.steps[0].decision==Decision::Accepted);CHECK(m.steps[0].evidence.verdict==Verdict::Proven);CHECK(reference::evaluate(a.get(m.output),{UINT32_MAX})==UINT32_MAX-4);
    const std::vector<std::string> expected_inputs{"profile","wrap-model"};
    const std::vector<std::string> expected_environment{"locale","schedule"};
    CHECK(m.steps[0].inputs==expected_inputs);
    CHECK(m.steps[0].environment==expected_environment);
    CHECK(e.measurements.size()==1);auto id=save(a,m);CHECK(load(a,id)==m);CHECK(replay(a,reg,id).exact);CHECK(valid_digest(pipeline_id(r))&&valid_digest(evidence_id(m)));auto forged_evidence=m;forged_evidence.steps[0].evidence.artifact=a.put("fabricated evidence");auto fake=save(a,forged_evidence);CHECK(!replay(a,reg,fake).matched);CHECK(save(a,run(a,reg,r).manifest)==id);
    auto manifest=encode(m);for(std::size_t n=0;n<manifest.size();n+=17)rejects([&]{decode_manifest(std::string_view(manifest).substr(0,n));});rejects([&]{decode_manifest(manifest+"x");});auto forged=m;forged.steps[0].selected=r.ir;rejects([&]{encode(forged);});
    auto sem=r;sem.reproducibility=Reproducibility::Semantic;auto sem_result=run(a,reg,sem).manifest;sem_result.output=sem.ir;sem_result.steps[0].selected=sem.ir;sem_result.steps[0].candidate=sem.ir;sem_result.steps[0].evidence.artifact=a.put("alternate equivalent canonical expression");auto sem_replay=replay(a,reg,save(a,sem_result));CHECK(sem_replay.matched&&!sem_replay.exact);
    auto packed=pack(a,id);CHECK(unpack(b,packed)==id);auto regb=reference::registry(b,exe);CHECK(replay(b,regb,id).matched);CHECK(pack(b,id)==packed);auto bad=packed;bad.back()^=1;rejects([&]{unpack(b,bad);});rejects([&]{unpack(b,packed+"x");});
    Cache cache;cache.remember(a,id);CHECK(cache.find(a,r)==id);auto changed=r;changed.inputs["profile"].epoch++;CHECK(!cache.find(a,changed));CHECK(recipe_id(r)!=recipe_id(changed));CHECK(diff(m,run(a,reg,changed).manifest).find("inputs/profile")!=std::string::npos);auto stale=r;stale.inputs["profile"].target=hash("other target");rejects([&]{encode(stale);});
    RevisionGate gate(1);CHECK(gate.publish(m));CHECK(gate.current()==id);gate.advance(2);CHECK(!gate.publish(m));CHECK(!gate.current());changed.revision=2;CHECK(gate.publish(run(a,reg,changed).manifest));rejects([&]{gate.advance(2);});
    RevisionGate strict(r);CHECK(strict.publish(m));auto different=r;different.inputs["profile"].epoch++;CHECK(!strict.publish(run(a,reg,different).manifest));
    auto wrong_source=r;wrong_source.source=a.put("rpn1 32 1 77");rejects([&]{run(a,reg,wrong_source);});
    auto multi=r;multi.stages.push_back(multi.stages.front());auto mm=run(a,reg,multi).manifest;CHECK(mm.steps.size()==2&&mm.steps[1].before==mm.steps[0].selected&&mm.output==m.output);CHECK(replay(a,reg,save(a,mm)).exact);
    auto false_guard=r;false_guard.inputs["wrap-model"].content=a.put("signed-trapping");auto fg=run(a,reg,false_guard).manifest;CHECK(fg.steps[0].decision==Decision::Fallback&&fg.output==r.ir&&fg.steps[0].candidate.empty());
    auto tiny=r;tiny.stages[0].budget.steps=1;auto failing=run(a,reg,tiny).manifest;CHECK(failing.steps[0].decision==Decision::Error&&failing.output==r.ir);
    auto missing=r;missing.stages[0].pass.version="99";rejects([&]{run(a,reg,missing);});auto wrong=reference::registry(a,a.put("other toolchain"));rejects([&]{replay(a,wrong,id);});
    auto cache_input=r;cache_input.inputs["cache"]={Category::Cache,a.put("cached facts"),0,{}};cache_input.stages[0].reads.insert(cache_input.stages[0].reads.begin(),"cache");rejects([&]{encode(cache_input);});auto env=r;env.stages[0].environment.push_back("wall-clock");rejects([&]{encode(env);});
    auto unknown=r;unknown.stages[0].pass={"unknown","1",a.put("unknown implementation")};reg.add_pass(unknown.stages[0].pass,[](Context& c,std::string_view s){(void)c.environment("secret-env");return Bytes(s);});CHECK(run(a,reg,unknown).manifest.steps[0].decision==Decision::Error);
    auto swallowed=r;swallowed.stages[0].pass={"swallowed","1",a.put("swallowed error fixture")};reg.add_pass(swallowed.stages[0].pass,[](Context& c,std::string_view input){try{(void)c.input("undeclared");}catch(...){}return Bytes(input);});CHECK(run(a,reg,swallowed).manifest.steps[0].decision==Decision::Error);
    auto badpass=r;badpass.stages[0].pass={"badpass","1",a.put("untrusted optimizer fixture")};reg.add_pass(badpass.stages[0].pass,[](Context&,std::string_view){return reference::canonicalize("rpn1 32 1 77");});auto refused=run(a,reg,badpass).manifest;CHECK(refused.steps[0].evidence.verdict==Verdict::Refuted&&refused.output==r.ir);CHECK(!refused.steps[0].candidate.empty());
    auto nonlinear=reference::recipe(a,"rpn1 8 1 x0 x0 mul 0 add",exe);auto unproved=run(a,reg,nonlinear).manifest;CHECK(unproved.steps[0].evidence.verdict==Verdict::Bounded&&unproved.steps[0].decision==Decision::Fallback);nonlinear.allow_bounded=true;auto bounded=run(a,reg,nonlinear).manifest;CHECK(bounded.steps[0].decision==Decision::Accepted&&bounded.steps[0].evidence.checked==256);for(unsigned n=0;n<256;++n)CHECK(reference::evaluate(a.get(bounded.output),{n})==((n*n)&255));
    auto test_only=reference::recipe(a,"rpn1 32 1 x0 x0 mul 0 add",exe);test_only.allow_bounded=true;auto to=run(a,reg,test_only).manifest;CHECK(to.steps[0].evidence.verdict==Verdict::Tested&&to.steps[0].decision==Decision::Fallback);
    auto retained=reference::recipe(a,"rpn1 32 1 x0 0 add",exe,{.profile="retain"});CHECK(run(a,reg,retained).manifest.output==retained.ir);
    rejects([&]{reference::canonicalize("rpn1 32 1 add");});rejects([&]{reference::canonicalize("rpn1 8 1 999");});rejects([&]{reference::canonicalize("rpn1 32 1 x2");});
    std::vector<std::thread> threads;std::vector<Digest> ids(8);for(std::size_t i=0;i<ids.size();++i)threads.emplace_back([&,i]{ids[i]=save(a,run(a,reg,r).manifest);});for(auto& t:threads)t.join();for(auto& d:ids)CHECK(d==id);
    auto corrupt=a.put("integrity fixture");{std::ofstream f(cleanup.p/"a"/"objects"/corrupt);f<<"modified";}rejects([&]{a.get(corrupt);});rejects([&]{a.put("integrity fixture");});
    std::cout<<"Capsule SDK, integrity, replay, validation, budgets, cache and concurrency tests passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
