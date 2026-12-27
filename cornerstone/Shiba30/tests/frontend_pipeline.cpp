#include <shiba30/frontend_core.hpp>
#include <shiba30_features.h>
#include <cassert>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace shiba30::frontend;
namespace {
int parse(sh_context* c,const sh_request* r,void*) {
    const std::string text(static_cast<const char*>(r->data),r->size);
    sh_node leaf{"pipeline.leaf",text.c_str(),0,r->size,nullptr,0};
    auto id=sh_add(c,SH_AST,&leaf);if(id==SH_NONE)return 0;
    return sh_set_root(c,SH_AST,id);
}
registry make_registry() {
    auto r=language_neutral_registry();
    r.add_service({"pipeline.parser",role::parser,{},[](sh_context* c){
        return sh_register(c,SH_LANGUAGE,"pipeline-lang",parse,nullptr)&&
               sh_set_language(c,"pipeline-lang");
    }});
    return r;
}
profile language(std::string name,std::string base="ShibaCore") {
    profile p;p.name=std::move(name);p.base=std::move(base);
    p.services={{role::parser,"pipeline.parser"}};return p;
}
std::vector<std::string> names(const translation& t) {
    std::vector<std::string> result;
    for(const auto& record:t.pipeline_trace())result.push_back(record.name);
    return result;
}
void profile_plan() {
    auto r=make_registry();
    auto base=language("pipeline-base");
    int first=0,after=0,stop=0,never=0;
    pipeline_plan plan;
    plan.add({"capture",artifact_level::input,[&](sh_context* c){
        ++first;size_t n{};auto p=sh_pipeline_original(c,&n);
        assert(std::string(p,n)=="hello");
        write_stage_payload(c,std::string_view("A\0B",3));return 1;
    }});
    plan.add({"rewrite",artifact_level::parsed,[&](sh_context* c){
        assert(sh_rewrite(c,sh_root(c,SH_AST),"pipeline.leaf","updated"));
        return 1;
    }});
    plan.add({"later",artifact_level::analyzed,[&](sh_context*){
        ++after;return 1;
    }});
    plan.before("prepare","capture").after("parse","rewrite").after("analyze","later");
    base.pipeline=plan;r.add_profile(base);
    auto derived=language("pipeline-child","pipeline-base");
    derived.pipeline=r.resolve("pipeline-base").pipeline;
    derived.pipeline->add({"graph-pass",artifact_level::adapted,[](sh_context* c) {
        const auto count=sh_instruction_count(c);assert(count==1);
        sh_instruction extra{"extra","generated",SH_NONE};
        auto id=sh_emit(c,&extra);assert(id==1);
        sh_edge edge{0,id,"test-edge"};return sh_connect(c,&edge);
    }});
    derived.pipeline->add({"never",artifact_level::adapted,[&](sh_context*){++never;return 1;}});
    derived.pipeline->after("adapt","graph-pass").after("graph-pass","never");
    derived.pipeline->relinquish_after("graph-pass",[&](const sh_context* c,std::string_view stage,artifact_level level){
        ++stop;assert(stage=="graph-pass"&&level==artifact_level::adapted);
        assert(sh_instruction_count(c)==2&&sh_edge_count(c)==1);
        assert(sh_pipeline_relinquished(c));
        assert(stage_payload(c,"capture")==std::string("A\0B",3));return 1;
    });
    r.add_profile(std::move(derived));r.validate();
    options opts;opts.target="graph";
    auto t=r.compile("pipeline-child","hello","hello.pipeline",opts);
    if(!t.ok())std::cerr<<t.error()<<'\n';
    assert(t.ok()&&t.relinquished()&&t.handoff_stage()=="graph-pass");
    assert(t.artifact()==artifact_level::adapted&&t.output().empty());
    assert(t.handoff_bytes().find("test-edge")!=std::string::npos);
    assert(t.handoff_bytes().find("\"semantic_status\":\"not-run\"")!=std::string::npos);
    assert(names(t)==(std::vector<std::string>{"input","capture","prepare","parse","rewrite",
            "analyze","later","transform","adapt","graph-pass"}));
    assert(first==1&&after==1&&stop==1&&never==0);
    // Owning translation survives the registry and callback objects associated
    // with regular services; a move retains the relinquished native context.
    auto moved=std::move(t);assert(!t.ok()&&sh_instruction_count(moved.native())==2);
    assert(moved.stage_payload("capture")==std::string("A\0B",3));
    auto normal=r.compile("pipeline-base","hello","hello.pipeline");
    assert(normal.ok()&&!normal.relinquished()&&normal.artifact()==artifact_level::delivered);
    assert(normal.output().find("updated")!=std::string::npos&&first==2&&after==2);
    options early;early.relinquish_after="prepare";
    auto prepared=r.compile("pipeline-child","hello","hello.pipeline",early);
    assert(prepared.ok()&&prepared.relinquished()&&prepared.handoff_bytes()=="hello");
    assert(sh_root(prepared.native(),SH_AST)==SH_NONE&&stop==1);
    options serialized;serialized.relinquish_after="serialize";
    auto payload=r.compile("pipeline-base","hello","hello.pipeline",serialized);
    assert(payload.ok()&&payload.relinquished()&&payload.output().empty());
    assert(payload.handoff_bytes().find("updated")!=std::string::npos);
}
void contracts_and_scripts() {
    auto r=make_registry();auto p=language("pipeline-scripts");
    pipeline_plan q;
    q.add_script("mull-report",artifact_level::parsed,"mull",
        "val S <- FS:Shiba; val n <- S:Node(S:Root()); S:Write(n:text);");
    q.after("parse","mull-report");
    if(sh_has_capability("script.lua")){
        q.add_script("lua-report",artifact_level::analyzed,"lua",
                     "lshiba30.write('lua:' .. shiba.source)");
        q.after("analyze","lua-report");
        q.add_script("lua-artifact",artifact_level::analyzed,"lua","lshiba30.write(shiba.data)");
        q.after("lua-report","lua-artifact");
    }
    if(sh_has_capability("script.tcl")){
        q.add_script("tcl-report",artifact_level::transformed,"tcl","puts -nonewline \"tcl:$shiba_source\"");
        q.after("transform","tcl-report");
    }
    p.pipeline=q;r.add_profile(p);
    auto t=r.compile("pipeline-scripts","hello");
    if(!t.ok())std::cerr<<t.error()<<'\n';
    assert(t.ok()&&t.stage_payload("mull-report")=="hello");
    if(sh_has_capability("script.lua")){assert(t.stage_payload("lua-report")=="lua:hello");assert(t.stage_payload("lua-artifact").find("pipeline.leaf")!=std::string::npos);}
    if(sh_has_capability("script.tcl"))assert(t.stage_payload("tcl-report")=="tcl:hello");
    options off;off.no_scripts=true;
    auto disabled=r.compile("pipeline-scripts","hello","x",off);
    assert(!disabled.ok()&&disabled.error().find("disabled")!=std::string::npos);
    pipeline_plan bad;
    bad.add({"wrong",artifact_level::adapted,[](sh_context*){assert(false);return 1;}})
       .after("parse","wrong");
    options mismatch;mismatch.pipeline=bad;
    auto wrong=r.compile("pipeline-scripts","abc","x",mismatch);
    assert(!wrong.ok()&&wrong.error().find("contract mismatch")!=std::string::npos);
    pipeline_plan immutable;
    immutable.add({"after-graph",artifact_level::adapted,[](sh_context* c){
        assert(!sh_rewrite(c,sh_root(c,SH_AST),"new-kind","invalid"));return 1;
    }}).after("adapt","after-graph");
    options graph;graph.target="graph";graph.pipeline=immutable;
    auto violation=r.compile("pipeline-scripts","abc","x",graph);
    assert(!violation.ok()&&violation.error().find("not mutable AST")!=std::string::npos);
    pipeline_plan cycle;
    cycle.add({"a",artifact_level::input,[](sh_context*){return 1;}})
         .add({"b",artifact_level::input,[](sh_context*){return 1;}})
         .after("a","b");
    bool rejected=false;try {cycle.after("b","a");}catch(const std::invalid_argument&){rejected=true;}
    assert(rejected);
}
sh_semantic_state model(sh_context*,void* raw) {
    ++*static_cast<int*>(raw);return SH_SEMANTIC_CHECKED;
}
void semantic_handoff() {
    auto r=make_registry();auto p=language("pipeline-model");
    int calls=0;
    r.add_service({"pipeline.model",role::semantic,{"pipeline.parser"},[&](sh_context* c){
        return sh_semantic_register(c,"pipeline-model",model,&calls)&&sh_semantic_select(c,"pipeline-model");
    }});
    p.services.emplace(role::semantic,"pipeline.model");p.semantic_default=true;
    pipeline_plan plan;
    plan.add({"syntax-consumer",artifact_level::parsed,[&](sh_context* c){
        assert(calls==0&&sh_semantic_status(c)==SH_SEMANTIC_NOT_RUN);return 1;
    }}).after("parse","syntax-consumer").relinquish_after("syntax-consumer");
    p.pipeline=plan;r.add_profile(std::move(p));
    auto syntax=r.compile("pipeline-model","hello");
    assert(syntax.ok()&&syntax.relinquished()&&syntax.semantic_status()==SH_SEMANTIC_NOT_RUN&&calls==0);
    options checked;checked.relinquish_after="analyze";
    auto typed=r.compile("pipeline-model","hello","x",checked);
    assert(typed.ok()&&typed.relinquished()&&typed.semantic_status()==SH_SEMANTIC_CHECKED&&calls==1);
}
int reject_handoff(const sh_context*,const char*,sh_artifact_level,void*) { return 0; }
int sink(sh_context*,const sh_request*,void* raw){++*static_cast<int*>(raw);return 1;}
int custom(sh_context* c,void* raw){++*static_cast<int*>(raw);return sh_pipeline_write(c,"ok",2);}
void c_api() {
    std::unique_ptr<sh_context,decltype(&sh_free)> c(sh_new_core(),sh_free);assert(c);
    assert(sh_register(c.get(),SH_LANGUAGE,"pipeline-lang",parse,nullptr));
    assert(sh_set_language(c.get(),"pipeline-lang"));
    int delivered=0,called=0;
    assert(sh_register(c.get(),SH_SINK,"test-sink",sink,&delivered));
    sh_pipeline_stage stage{"manual",SH_ARTIFACT_PARSED,custom,&called};
    assert(sh_pipeline_add_stage(c.get(),&stage));
    assert(sh_pipeline_stage_count(c.get())==9);
    assert(!sh_pipeline_add_stage(c.get(),&stage));
    assert(sh_set_pipeline(c.get(),"val S <- FS:Shiba; S:UseInput(); S:Parse(); S:Stage(\"manual\");"
                                 " S:Relinquish(); S:Transform(); S:Serialize(); S:Deliver();"));
    sh_options o{};o.no_preprocess=1;o.sink="test-sink";
    assert(sh_compile(c.get(),"hi",2,"test",&o));
    assert(std::string(sh_pipeline_relinquished(c.get()))=="manual");
    assert(delivered==0&&called==1&&stage_payload(c.get(),"manual")=="ok");
    size_t n{};auto bytes=static_cast<const char*>(sh_pipeline_handoff_bytes(c.get(),&n));
    assert(bytes&&std::string(bytes,n).find("pipeline.leaf")!=std::string::npos);
    assert(sh_pipeline_reset(c.get()));
    assert(sh_pipeline_relinquish_after(c.get(),"adapt",nullptr,nullptr));
    // AST target skips Adapt. Requested stop must fail, with no sink effect.
    assert(!sh_compile(c.get(),"hi",2,"test",&o)&&delivered==0);
    assert(!sh_pipeline_relinquished(c.get()));
    assert(sh_pipeline_relinquish_after(c.get(),"serialize",nullptr,nullptr));
    assert(sh_compile(c.get(),"hi",2,"test",&o)&&delivered==0);
    assert(sh_pipeline_relinquish_after(c.get(),"serialize",reject_handoff,nullptr));
    assert(!sh_compile(c.get(),"hi",2,"test",&o)&&delivered==0&&!sh_pipeline_relinquished(c.get()));
    assert(sh_pipeline_relinquish_after(c.get(),nullptr,nullptr,nullptr));
    assert(sh_compile(c.get(),"hi",2,"test",&o)&&delivered==1);
    assert(!sh_pipeline_relinquished(c.get()));
}
}
int main() {
    profile_plan();contracts_and_scripts();semantic_handoff();c_api();
    std::cout<<"pipeline ownership, interleaving, contracts, scripts and relinquishment passed\n";
}
