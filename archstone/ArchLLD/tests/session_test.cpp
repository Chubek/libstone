#include <archlld/session.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <atomic>
using namespace archlld;
namespace {
int checks=0;
void check(bool yes){++checks;if(!yes)throw std::runtime_error("session check failed: "+std::to_string(checks));}
template<class F> void rejects(F&& f){++checks;try{f();}catch(const std::runtime_error&){return;}throw std::runtime_error("expected rejection");}
struct Temp {std::filesystem::path path=std::filesystem::temp_directory_path()/("archlld-session-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));~Temp(){std::filesystem::remove_all(path);}};
}
int main(){
    Temp tmp;SessionStore a(tmp.path),b(tmp.path);
    auto h=a.put("abc");check(h=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check(b.put("abc")==h);check(b.get(h)=="abc");check(a.put("")=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    auto h2=a.put("def"), h3=a.put("ghi"), h4=a.put(std::string("A\0B",3));check(b.get(h4)==std::string("A\0B",3));
    auto batch=a.put_many({"batch-a","batch-b","batch-a",std::string_view("x\0y",3)});
    check(batch.size()==4&&batch[0]==batch[2]&&batch[0]!=batch[1]);
    check(b.get_many({batch[3],batch[0],batch[1],batch[0]})==
          std::vector<std::string>{std::string("x\0y",3),"batch-a","batch-b","batch-a"});
    check(a.put_many({}).empty()&&a.get_many({}).empty());
    rejects([&]{a.get_many({h,std::string(64,'0')});});
    rejects([&]{a.get_many({h,"not-an-id"});});
    std::string too_large(16*1024*1024,'x');
    auto journal_size=[&]{std::uintmax_t n=0;for(auto& e:std::filesystem::directory_iterator(tmp.path/"journal"))if(e.is_regular_file())n+=e.file_size();return n;};
    auto size_before=journal_size();
    rejects([&]{a.put_many({"not-written",too_large});});
    check(journal_size()==size_before);
    Snapshot s=a.head("main");check(s.revision==0);
    s.inputs["main.o"]=h;s.inputs["lib.o"]=h2;
    s.outputs["link.map"]={h3,{{"main.o",h},{"lib.o",h2}}};
    s.outputs["exe"]={h4,{{"link.map",h3}}};s.outputs["lib-cache"]={h2,{{"lib.o",h2}}};
    auto first=a.commit("main",0,s);check(first.revision>0&&first.operation=="commit");check(b.head("main")==first);
    auto branch=b.fork("dev",first.revision);check(branch.parent==first.revision&&branch.source==first.revision&&branch.outputs==first.outputs);
    auto change=first;change.inputs["main.o"]=h3;
    auto next=b.commit("main",first.revision,change);
    check(next.outputs.size()==1&&next.outputs.contains("lib-cache"));check(a.head("dev")==branch);
    check(SessionStore::compare(first,next)==SessionDiff{{"main.o"},{"exe","link.map"}});
    rejects([&]{a.commit("main",first.revision,first);});
    auto restored=a.restore("main",next.revision,first.revision);
    check(restored.outputs==first.outputs&&restored.source==first.revision&&restored.parent==next.revision);
    check(a.history("main").size()==3&&a.history("dev").size()==1);
    check(b.snapshot(first.revision)==first);
    auto cyc=restored;cyc.outputs["c1"]={h,{{"c2",h}}};cyc.outputs["c2"]={h,{{"c1",h}}};
    rejects([&]{a.commit("main",restored.revision,cyc);});
    auto invalid=restored;invalid.inputs["bad"]=std::string(64,'0');
    rejects([&]{a.commit("main",restored.revision,invalid);});
    rejects([&]{a.get(std::string(64,'0'));});
    rejects([&]{a.fork("dev",next.revision);});
    std::atomic<int> success=0,conflict=0;
    auto race=[&](SessionStore& store){try{store.commit("main",restored.revision,restored);success++;}catch(const std::runtime_error&){conflict++;}};
    std::thread t1(race,std::ref(a)),t2(race,std::ref(b));t1.join();t2.join();check(success==1&&conflict==1);
    auto latest=a.head("main");
    // Simulate interrupted append: ZethaLOG recovers incomplete last header.
    auto journal=tmp.path/"journal";std::filesystem::path segment;
    for(const auto& e:std::filesystem::directory_iterator(journal))if(e.is_regular_file())segment=e.path();
    check(!segment.empty());
    {std::ofstream f(segment,std::ios::binary|std::ios::app);f.write("xyz",3);}
    SessionStore recovered(tmp.path);check(recovered.head("main")==latest&&recovered.get(h4)==std::string("A\0B",3));
    check(recovered.history("main").size()==4);
    // A fully written frame with a damaged payload is corruption, not an
    // incomplete append. Never silently rebuild a different session.
    {std::fstream f(segment,std::ios::binary|std::ios::in|std::ios::out);
     f.seekg(35);char x=0;f.read(&x,1);f.seekp(35);f.put(static_cast<char>(x^1));}
    rejects([&]{(void)recovered.head("main");});
    std::cout<<checks<<" session checks passed\n";
}
