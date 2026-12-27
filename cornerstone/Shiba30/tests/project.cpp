#include <shiba30/project.hpp>
#include <shiba30/project_incremental.hpp>
#include <sstream>
#include <shiba30/frontend.hpp>
#include <cassert>
#include <chrono>
#include <iostream>

using namespace shiba30;
namespace pr=shiba30::project;

template<class F> void rejects(F&& f){bool rejected=false;try{f();}catch(const shiba30::error&){rejected=true;}assert(rejected);}

int main(){
    std::atomic<int> calls=0;
    pr::compiler simple=[&](const pr::snapshot& s,pr::source_id id,std::stop_token token){
        pr::checkpoint(token);++calls;auto& unit=s.get(id);pr::frontend_result r;
        r.ok=true;r.semantics=SH_SEMANTIC_CHECKED;r.prepared_source=unit.bytes;
        // A tiny independent word frontend used to deterministically exercise
        // cache and stable-node machinery rather than relying on C AST shape.
        pr::raw_node root{0,"module","",0,unit.bytes.size(),{},{{0,unit.bytes.size()}},{},SH_NONE};
        r.nodes.push_back(root);
        for(size_t i=0;i<unit.bytes.size();++i){
            if(unit.bytes[i]==' ')continue;
            sh_id n=static_cast<sh_id>(r.nodes.size());
            r.nodes[0].children.push_back(n);
            r.nodes.push_back({n,"word",unit.bytes.substr(i,1),i,i+1,{},{{i,i+1}},
                               pr::type_fact{"word",0,false,false,false,0},SH_NONE});
        }
        // Dependency data affects products even if the user's text does not.
        for(auto dep:unit.imports)r.output+=s.get(dep).bytes;
        return r;
    };
    pr::workspace p(simple,true);
    auto a=p.put("a.lang","A","words","a"),b=p.put("b.lang","B","words","b"),
         c=p.put("c.lang","C","words","c"),unrelated=p.put("d.lang","D","words","d");
    p.set_imports(a,{"B"});p.set_imports(b,{"C"});p.set_imports(c,{"B"});
    assert(p.view().closure(a)==(std::set<pr::source_id>{a,b,c}));
    auto ra=p.query(a),rd=p.query(unrelated);
    assert(calls==2&&p.query(a)==ra);
    auto original_id=ra->nodes.at(1).id;
    assert(ra->get(original_id).raw.type->spelling=="word"&&ra->at(0).size()==2);
    assert(p.put("a.lang","A","words","a")==a);
    assert(p.query(a)==ra&&calls==2);
    p.put("c.lang","C","words","changed");
    auto new_a=p.query(a);
    assert(new_a!=ra&&calls==3&&new_a->nodes.at(1).id==original_id);
    assert(p.query(unrelated)==rd);
    p.put("a.lang","A","words","x a");
    auto moved=p.query(a);assert(moved->nodes.at(2).id==original_id);
    p.rename(a,"new-a.lang","newA");
    assert(p.view().by_module("newA")==a&&p.view().by_path("new-a.lang")==a);
    rejects([&]{(void)p.view().by_module("A");});
    rejects([&]{p.erase(b);});
    rejects([&]{p.set_imports(a,{"missing"});});
    // A changed project snapshot cannot accept stale edit previews.
    auto before=p.view();auto& first=before.get(a);auto& second=before.get(b);
    std::vector<pr::guarded_edit> edits{{a,first.revision,0,1,"x","y"},{b,second.revision,0,1,"b","z"}};
    auto preview=pr::prepare(before,edits);
    assert(p.view().get(a).bytes=="x a"&&preview.after.get(a).bytes=="y a");
    assert(preview.after.get(b).bytes=="z");
    p.put("d.lang","D","words","other");
    assert(!p.commit(preview));
    preview=pr::prepare(p.view(),edits);assert(p.commit(preview));
    assert(p.view().get(a).bytes=="y a"&&p.view().get(b).bytes=="z");
    auto stale=edits;stale[1].expected="invalid";
    rejects([&]{(void)pr::prepare(p.view(),stale);});
    auto snapshot=p.view();
    rejects([&]{(void)pr::prepare(snapshot,{{a,snapshot.get(a).revision,0,1,"y","x"},{a,snapshot.get(a).revision,0,0,"","!"}});});
    // Bulk read shares unchanged cache entries and respects cancellation.
    auto all=p.query_many({a,b,c,unrelated},4);
    assert(all.size()==4&&all[0]->source==a&&all[1]->source==b);
    std::stop_source stop;stop.request_stop();
    rejects([&]{(void)p.query(a,stop.get_token());});
    // An in-flight query may not publish stale dependency products.
    std::promise<void> entered,release;auto release_future=release.get_future();
    pr::workspace racing([&](const pr::snapshot& s,pr::source_id id,std::stop_token tok){
        entered.set_value();release_future.wait();return simple(s,id,tok);
    },true);
    auto race=racing.put("race","R","words","a");
    auto task=std::async(std::launch::async,[&]{rejects([&]{(void)racing.query(race);});});
    entered.get_future().wait();
    racing.put("race","R","words","b");release.set_value();task.get();
    // Discovery is returned explicitly, never cached until reconciled.
    pr::source_id target{};
    pr::workspace discover([&](const pr::snapshot& s,pr::source_id id,std::stop_token tok){
        auto r=simple(s,id,tok);if(id!=target)r.discovered_imports=std::set{target};return r;
    });
    auto source=discover.put("src","Src","words","s");
    target=discover.put("dep","Dep","words","d");
    auto pending=discover.query(source);assert(!pending->imports_current);
    assert(discover.reconcile(*pending));auto complete=discover.query(source);assert(complete->imports_current);
    rejects([&]{(void)discover.reconcile(*pending);});

    // Source/module IDs, cycles, revisions and the monotonic allocation
    // counter survive persistence. Removed IDs cannot reappear after restore.
    auto retired=p.put("old","old","words","o");p.erase(retired);
    std::stringstream storage;
    pr::snapshot_io::save(storage,p.view());
    auto restored=pr::workspace::restore(pr::snapshot_io::load(storage),simple);
    assert(restored->view().by_module("newA")==a&&restored->view().get(b).bytes=="z");
    assert(restored->view().closure(a)==(std::set<pr::source_id>{a,b,c}));
    assert(restored->put("new","new","words","n").value>retired.value);
    std::stringstream corrupt("SHIBA30-PROJECT/1\n");
    rejects([&]{(void)pr::snapshot_io::load(corrupt);});

    // Real incremental partition adapter uses exact source reset boundaries:
    // one changed independent statement gets parsed, other parse products
    // (including diagnostics and type facts) are reused and remapped.
    size_t fragment_calls=0;
    pr::workspace partitioned(pr::partitioned_compiler(pr::lines,[&](const pr::snapshot&,pr::source_id,string_view text,std::stop_token){
        ++fragment_calls;pr::frontend_result r;r.ok=true;r.semantics=SH_SEMANTIC_CHECKED;
        r.original_source=text;r.prepared_source=text;r.original_file="fragment";r.physical_snapshot=true;
        r.nodes.push_back({0,"line",string(text),0,text.size(),{},{{0,text.size()}},
                           pr::type_fact{"line",0,false,false,false,0},SH_NONE});
        return r;
    }));
    auto parts=partitioned.put("parts","Parts","line-language","a\nb\nc\n");
    auto dep=partitioned.put("dependency","Dep","line-language","d\n");
    partitioned.set_imports(parts,{"Dep"});
    auto first_parts=partitioned.query(parts);assert(fragment_calls==3&&pr::partition_statistics(*first_parts).rebuilt==3);
    auto c_identity=first_parts->nodes.at(3).id;
    partitioned.put("parts","Parts","line-language","a\nlonger\nc\n");
    auto second_parts=partitioned.query(parts);
    auto counts=pr::partition_statistics(*second_parts);
    assert(fragment_calls==4&&counts.reused==2&&counts.rebuilt==1&&second_parts->nodes.at(3).id==c_identity&&
           second_parts->nodes.at(3).raw.begin==9);
    partitioned.put("dependency","Dep","line-language","changed\n");
    auto third_parts=partitioned.query(parts);
    assert(fragment_calls==7&&pr::partition_statistics(*third_parts).reused==0);
    // Adding an already-transitive dependency changes the root's direct imports
    // without changing the set or revisions in its transitive closure.
    auto indirect=partitioned.put("indirect","Indirect","line-language","i\n");
    partitioned.set_imports(dep,{"Indirect"});
    auto before_direct=partitioned.query(parts);
    auto calls_before_direct=fragment_calls;
    auto stamp_before=before_direct->dependencies;
    partitioned.set_imports(parts,{"Dep","Indirect"});
    auto after_direct=partitioned.query(parts);
    assert(after_direct->dependencies.size()==stamp_before.size());
    assert(fragment_calls==calls_before_direct+3&&pr::partition_statistics(*after_direct).reused==0);
    (void)indirect;

#ifndef SHIBA30_PROJECT_STANDALONE_TEST
    // Actual public frontend API: parse, check and cache C23 syntax/semantics,
    // copy AST/type/binding facts, and recompile an edited document.
    frontend::options opts;opts.semantic=true;
    pr::workspace native(pr::registry_compiler(frontend::core_registry(),opts));
    auto id=native.put("main.c","main","c23","int f(void){return 1;}");
    auto result=native.query(id);
    assert(result->frontend.ok&&result->frontend.semantics==SH_SEMANTIC_CHECKED&&!result->nodes.empty());
    assert(std::any_of(result->nodes.begin(),result->nodes.end(),[](auto& n){return n.raw.type.has_value();}));
    assert(std::any_of(result->nodes.begin(),result->nodes.end(),[](auto& n){return n.raw.original_span.has_value();}));
    native.put("main.c","main","c23","int f(void){return missing;}");
    auto bad=native.query(id);
    assert(!bad->frontend.ok&&!bad->frontend.diagnostics.empty());
#endif
    std::cout<<"Project snapshots, dependency cache, node IDs, concurrency and editor edits passed\n";
}
