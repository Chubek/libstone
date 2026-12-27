#include <shiba30/diagnostic_products.hpp>
#include <shiba30/frontend.hpp>
#include <cassert>
#include <iostream>

using namespace shiba30;
namespace pr=shiba30::project;
namespace prod=shiba30::products;
template<class F> void rejects(F&& f){bool rejected=false;try{f();}catch(const shiba30::error&){rejected=true;}assert(rejected);}

int main(){
    // UTF-16 counts a non-BMP character as two code units; UTF-8 byte
    // offsets within that scalar or within a CRLF terminator are rejected.
    string unicode="a\xF0\x9F\x98\x80" "b\r\n" "\xC3\xA9" "z";
    prod::utf16_index index(unicode);
    assert(index.locate(5).line==0&&index.locate(5).character==3);
    assert(index.locate(6).character==4&&index.locate(8).line==1&&index.locate(8).character==0);
    assert(index.locate(10).character==1);
    rejects([&]{(void)index.locate(3);});rejects([&]{(void)index.locate(7);});
    rejects([&]{prod::utf16_index invalid("\xC0\xAF");});
    prod::utf16_index long_index{string_view(unicode)}; // immutable owning string retained
    assert(long_index.locate(unicode.size()).character==2);
    string large(1024,'x');large+="\r\ny";
    prod::utf16_index checkpoints(large);assert(checkpoints.locate(1025-1).character==1024);
    assert(checkpoints.locate(1026).line==1&&checkpoints.locate(1027).character==1);
    assert(prod::file_uri("/tmp/a b#c").find("a%20b%23c")!=string::npos);

    pr::source_id primary{},dependency{},dependent{};
    pr::compiler compiler=[&](const pr::snapshot& s,pr::source_id id,std::stop_token stop){
        pr::checkpoint(stop);auto& unit=s.get(id);
        pr::frontend_result r;r.ok=true;r.semantics=SH_SEMANTIC_CHECKED;
        r.prepared_source=unit.bytes;r.original_source=unit.bytes;r.original_file=unit.path;r.physical_snapshot=true;
        if((id==primary&&(unit.bytes!="ok"||s.get(dependency).bytes!="fixed"))||
           (id==dependent&&s.get(dependency).bytes=="broken")){
            r.ok=false;r.semantics=SH_SEMANTIC_INVALID;
            r.diagnostics.push_back({"demo.error","bad input",unit.path,"",SH_DIAG_ERROR,{{0,1}},1,1,0});
        }
        return r;
    };
    pr::workspace ws(compiler);
    primary=ws.put("/tmp/main.fake","main","fake","no");
    dependency=ws.put("/tmp/dep.fake","dep","fake","bad");
    dependent=ws.put("/tmp/other.fake","other","fake","x");
    ws.set_imports(primary,{"dep"});ws.set_imports(dependent,{"dep"});
    auto base=ws.view();
    prod::repair_target target{primary,"demo.error","bad input",{{0,1}}};
    prod::project_proposal p{"repair","edit both",
        {{primary,base.get(primary).revision,0,2,"no","ok"},
         {dependency,base.get(dependency).revision,0,3,"bad","fixed"}},
        2,SH_REPAIR_MACHINE_APPLICABLE};
    auto lsp=prod::lsp_workspace_edit(base,p.edits,{{primary,7},{dependency,8}});
    assert(lsp.find("documentChanges")!=string::npos&&lsp.find("\"version\":7")!=string::npos&&
           lsp.find("\"version\":8")!=string::npos);
    rejects([&]{(void)prod::lsp_workspace_edit(base,p.edits,{{primary,7}});});
    prod::project_repair_engine engine;
    engine.provider("cross",[p](auto&,auto&,size_t,auto){return std::vector{p};});
    assert(engine.generate(base,target).size()==1);
    engine.validator("custom",[](const pr::preview& result,std::stop_token){
        assert(result.changed.size()==2);return repair_evidence{"","validated custom constraints",SH_REPAIR_PASS};
    });
    auto accepted=engine.evaluate(ws,p,target);
    assert(accepted.state()==SH_REPAIR_VALIDATED&&accepted.preview()&&accepted.evidence().size()==5);
    assert(prod::render_json(accepted).find("frontend:other")!=string::npos);
    assert(ws.view().get(primary).bytes=="no");
    auto bad=p;bad.edits[1].replacement="broken";
    auto rejected=engine.evaluate(ws,bad,target);
    assert(rejected.state()==SH_REPAIR_REJECTED&&!rejected.commit(ws));
    prod::project_repair_engine uncertain;
    uncertain.validator("proof-unavailable",[](const pr::preview&,std::stop_token){
        return repair_evidence{"","not established",SH_REPAIR_UNKNOWN};
    });
    auto inconclusive=uncertain.evaluate(ws,p,target);
    assert(inconclusive.state()==SH_REPAIR_INCONCLUSIVE&&!inconclusive.commit(ws));
    auto stale=p;stale.edits[0].revision=0;
    assert(engine.evaluate(ws,stale,target).state()==SH_REPAIR_REJECTED);
    assert(accepted.commit(ws)&&ws.view().get(primary).bytes=="ok"&&ws.view().get(dependency).bytes=="fixed");
    assert(!accepted.commit(ws)); // guarded project transaction cannot replay

    prod::report report;report.file="/tmp/emoji.c";report.source=unicode;report.physical_snapshot=true;
    report.diagnostics.push_back({"unicode","physical span",report.file,"",SH_DIAG_WARNING,{{1,5}},1,2,0});
    report.diagnostics.push_back({"unknown","logical only","","macro",SH_DIAG_ERROR,{},0,0,12});
    prod::action action;action.candidate.id="emoji.fix";action.candidate.explanation="replace emoji";
    action.candidate.state=SH_REPAIR_VALIDATED;action.candidate.applicability=SH_REPAIR_MACHINE_APPLICABLE;
    action.guarded=true;action.edits={{report.id,report.revision,1,5,unicode.substr(1,4),"z"}};
    report.actions.push_back(action);
    auto transport=prod::render_lsp(report,3);
    assert(transport.find("\"edit\":{\"documentChanges\"")!=string::npos);
    assert(prod::render_lsp(report).find("\"disabled\":{")!=string::npos);
    assert(transport.find("\"character\":3")!=string::npos&&transport.find("\"unlocated\":[{")!=string::npos);
    report.physical_snapshot=false;transport=prod::render_lsp(report);
    assert(transport.find("\"diagnostics\":[]")!=string::npos);
    assert(prod::render_json(report).find("\"semanticStatus\":\"not-run\"")!=string::npos);

    // Independent recovery fragments accumulate distinct diagnostics; failures
    // or incompleteness from those probes cannot change the whole-file verdict.
    string bad_text="xx\nyy";
    auto recover=prod::recover_fragments(bad_text,{{0,2},{3,5}},[](string_view fragment,std::stop_token){
        pr::frontend_result r;r.original_source=fragment;r.original_file="fragment";r.physical_snapshot=true;
        r.diagnostics.push_back({"parser","expected token","fragment","",SH_DIAG_ERROR,{{0,1}},1,1,0});return r;
    },"full");
    assert(recover.size()==2&&recover[1].span->first==3&&recover[1].line==2);

#ifndef SHIBA30_PROJECT_STANDALONE_TEST
    auto registry=frontend::core_registry();frontend::options options;options.semantic=true;
    auto checked=registry.compile("c23","int f(void){return missing;}","/tmp/demo.c",options);
    auto captured=prod::capture(checked,true);
    assert(!captured.ok&&!captured.diagnostics.empty()&&captured.physical_snapshot);
    assert(prod::render_json(captured).find("shiba.frontend.diagnostics/1")!=string::npos);
    // A reader-generated source is a distinct snapshot: even if its native
    // diagnostic is located, no LSP edit/range may be claimed on user bytes.
    registry.add_service({"test.reader",frontend::role::reader,{}, {},[](auto,auto){return string("int f(void){return missing;}");}});
    frontend::profile synthetic;synthetic.name="synthetic";synthetic.base="c23";
    synthetic.services[frontend::role::reader]="test.reader";registry.add_profile(synthetic);
    auto changed=registry.compile("synthetic","not the generated program","/tmp/original.c",options);
    auto generated=prod::capture(changed,true);
    assert(!generated.physical_snapshot&&!generated.diagnostics.empty());
    for(auto& action:generated.actions)assert(!action.guarded);
    for(auto& d:generated.diagnostics)assert(!d.span);
    assert(prod::render_lsp(generated).find("\"diagnostics\":[]")!=string::npos);
#endif
    std::cout<<"Diagnostic products, UTF16, guarded project repair and evidence passed\n";
}
