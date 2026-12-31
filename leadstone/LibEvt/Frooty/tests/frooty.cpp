#include <libevt/frooty.hpp>
#include <iostream>
#include <stdexcept>
#ifndef _WIN32
#include <unistd.h>
#endif
using namespace libevt::frooty;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<'\n';return 1;}}while(false)
int main(){
 auto ir=parse("run 20; policy synth; timer slow after 10 priority 1 emit slow; timer fast every 5 priority 3 emit tick; prefer fast slow;");
 auto artifact=compile(ir);CHECK(verify(ir,artifact));CHECK(!artifact.certificate.empty());auto events=run(ir,artifact);CHECK(events.size()==5);CHECK(events[0].time==5);CHECK(events[1].timer=="fast");CHECK(events[2].timer=="slow");CHECK(events.back().time==20);
 auto bad=artifact;bad.certificate+="junk";CHECK(!verify(ir,bad));bad=artifact;bad.query+=" ";CHECK(!verify(ir,bad));auto changed=ir;changed.preferences={{"slow","fast"}};CHECK(!verify(changed,artifact));auto reversed=compile(changed);CHECK(verify(changed,reversed));CHECK(run(changed,reversed)[1].timer=="slow");
 auto disambiguated=parse("run 30; policy synth; timer a after 10 priority 2 emit a; timer b after 20 priority 3 emit b; timer c after 30 priority 1 emit c; prefer a b; prefer b c;");
 auto unique=compile(disambiguated);CHECK(unique.rank==Rank::interval);CHECK(verify(disambiguated,unique));auto forged=unique;forged.rank=Rank::neg_priority;CHECK(!verify(disambiguated,forged));
 auto shortest=parse("run 10; policy shortest; timer slow after 10 priority 10 emit slow; timer fast every 5 priority 1 emit tick;");CHECK(run(shortest,compile(shortest))[1].timer=="fast");
 auto fifo=parse("run 0; timer a after 0 priority 1 emit hit; timer b after 0 priority 5 emit hit;");auto out=run(fifo,compile(fifo));CHECK(out.size()==2);CHECK(out[0].timer=="a");
 auto rejects=[](auto fn){try{fn();}catch(const std::exception&){return true;}return false;};CHECK(rejects([]{parse("run 1; timer x every 0 priority 0 emit x;");}));CHECK(rejects([]{parse("run 1; policy synth; prefer a b;");}));CHECK(rejects([&]{auto impossible=ir;impossible.preferences.push_back({"slow","fast"});compile(impossible);}));CHECK(rejects([&]{Limits l;l.events=1;run(ir,artifact,l);}));auto saved=serialize(artifact);auto restored=deserialize(saved);CHECK(verify(ir,restored));CHECK(rejects([&]{deserialize(saved+"garbage");}));
 Routes routes;std::size_t routed=0;routes.bind("slow",[&](const Event& e,std::uint64_t now){if(now<e.time)throw std::runtime_error("early");++routed;});
 routes.bind("tick",[&](const Event& e,std::uint64_t now){if(now<e.time)throw std::runtime_error("early");++routed;});
 routes.validate(ir);Routes incomplete;incomplete.bind("tick",[](const Event&,std::uint64_t){});CHECK(rejects([&]{incomplete.validate(ir);}));CHECK(routed==0);
 auto live=execute(ir,artifact,EVT_NATIVE,[&](const Event& e,std::uint64_t now){routes.dispatch(e,now);});CHECK(live==events);CHECK(routed==5);
 auto long_ir=parse("run 70000; timer t every 1 priority 0 emit tick;");CHECK(run(long_ir,compile(long_ir)).size()==70000);
 CHECK(rejects([&]{Routes missing;execute(ir,artifact,EVT_VIRTUAL,[&](const Event& e,std::uint64_t now){missing.dispatch(e,now);});}));
 auto with_worker=parse("run 1; worker watcher poll source readable disconnect emit ready;");
 CHECK(with_worker.workers.size()==1);
 CHECK(with_worker.workers.front().interests==(EVT_READABLE|EVT_DISCONNECT));
 auto worker_proof=compile(with_worker);
 CHECK(rejects([&]{run(with_worker,worker_proof);}));
 CHECK(rejects([&]{routes.validate(with_worker);}));
 CHECK(rejects([]{parse("run 1; worker w poll d readable readable emit ready;");}));
 CHECK(rejects([]{parse("run 1; timer w after 1 priority 0 emit t; worker w poll d readable emit p;");}));
#ifndef _WIN32
 int fds[2];CHECK(pipe(fds)==0);
 WorkerBindings bindings{{"source",fds[0]}};
 auto idle=execute_with_workers(with_worker,worker_proof,EVT_NATIVE,bindings);
 CHECK(idle.empty());CHECK(close(fds[0])==0);CHECK(close(fds[1])==0);
#endif
 std::cout<<"Frooty DSL and checked Henpeck policy passed\n";
}
