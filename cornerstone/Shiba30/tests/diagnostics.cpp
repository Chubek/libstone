#include <shiba30/diagnostic_engine.hpp>
#include <shiba30_repair.h>
#include <iostream>
#include <memory>
#include <cstring>
#include <stdexcept>
#define CHECK(x) do { if(!(x))throw std::runtime_error("check failed: " #x); } while(0)
struct Observer {sh_context* ctx; unsigned count=0; bool recursive=false;};
static void observe(void* user,const sh_diag_record* r){
    auto& o=*static_cast<Observer*>(user);++o.count;
    o.recursive=sh_diag_report(o.ctx,r->code,"recursive",0,0,0,nullptr,0)!=0;
}
int main(){try{
    std::unique_ptr<sh_context,decltype(&sh_free)> context(sh_new(),sh_free);CHECK(context);
    shiba30::diagnostic_engine engine(context.get());
    CHECK(engine.catalog().size()>=9);
    engine.register_descriptor({"demo.note","Demo note","example","Custom diagnostic",SH_DIAG_NOTE});
    sh_diag_descriptor desc{};CHECK(sh_diag_catalog_find(context.get(),"demo.note",&desc));
    CHECK(std::strcmp(desc.title,"Demo note")==0);
    CHECK(!sh_diag_register(context.get(),&desc));
    Observer observer{context.get()};CHECK(sh_diag_set_consumer(context.get(),observe,&observer));
    const char original[]="int a;\nint b;\n";
    CHECK(sh_parse_c(context.get(),original,sizeof(original)-1,"physical.c"));
    engine.report("demo.note","",{{7,10}},"logical.c",77);
    CHECK(engine.size()==1 && observer.count==1 && !observer.recursive);
    auto r=engine.at(0);CHECK(r.code=="demo.note"&&r.message=="Demo note"&&r.file=="physical.c"&&r.span&&r.line==2&&r.byte_column==1&&r.logical_line==77&&r.logical_file=="logical.c");
    CHECK(engine.render(0).find("logical.c:77")!=std::string::npos);
    CHECK(engine.render(0,SH_DIAG_JSON).find("\"primary\":{")!=std::string::npos);
    engine.report("demo.note","",{{7,10}},"logical.c",77);CHECK(engine.size()==1);
    CHECK(!sh_diag_report(context.get(),"demo.note","bad span",1,0,999,nullptr,0));
    CHECK(!sh_diag_report(context.get(),"missing","",0,0,0,nullptr,0));
    sh_diag_info info{"rename only this declaration",0,0,0};
    sh_diag_label label{"declaration",11,12};
    const sh_diag_edit edit{11,12,"c",1}, alternative{11,12,"d",1};
    const sh_diag_fix fix{"rename b to c",&edit,1,SH_DIAG_MACHINE_APPLICABLE},
                      alt{"rename b to d",&alternative,1,SH_DIAG_MAYBE_INCORRECT};
    const sh_diag_suggestion suggestion{"choose a different name",&alt,1};
    const sh_diag_details details{&info,1,&label,1,&fix,1,&suggestion,1};
    engine.report_details("demo.note","rename candidate",details,{{11,12}});
    CHECK(engine.size()==2);
    auto structured=engine.render(1,SH_DIAG_JSON);
    CHECK(structured.find("rename only this declaration")!=std::string::npos &&
          structured.find("rename b to c")!=std::string::npos && structured.find("rename b to d")!=std::string::npos &&
          structured.find("\"expected\":\"b\"")!=std::string::npos);
    CHECK(engine.render(1).find("choose a different name")!=std::string::npos);
    sh_repair_summary summary{};CHECK(sh_repair_generate(context.get(),1,nullptr,&summary));
    bool direct=false, suggested=false;
    for(size_t i=0;i<sh_repair_count(context.get());++i){sh_repair_view view{};CHECK(sh_repair_get(context.get(),i,&view));
        if(std::strcmp(view.provider,"builtin-fix")!=0)continue;
        size_t bytes=0;const char* preview=sh_repair_preview(context.get(),i,&bytes);CHECK(preview);
        std::string result(preview,bytes);direct|=result=="int a;\nint c;\n";suggested|=result=="int a;\nint d;\n";
    }
    CHECK(direct&&suggested);
    size_t unchanged_size=0;const char* unchanged=sh_source(context.get(),&unchanged_size);
    CHECK(std::string(unchanged,unchanged_size)==original);
    const sh_diag_edit conflicting[]={{11,12,"c",1},{11,12,"d",1}};
    const sh_diag_fix bad_fix{"overlap",conflicting,2,SH_DIAG_MACHINE_APPLICABLE};
    const sh_diag_details bad_details{nullptr,0,nullptr,0,&bad_fix,1,nullptr,0};
    CHECK(!sh_diag_report_details(context.get(),"shiba.parser","invalid edit",0,0,0,nullptr,0,&bad_details));
    CHECK(engine.size()==2&&!engine.has_errors());
    const char invalid[]="int = ;";
    CHECK(!sh_parse_c(context.get(),invalid,sizeof(invalid)-1,"bad.c"));
    CHECK(engine.has_errors() && engine.size()>=1);
    auto saved=engine.records(); CHECK(!saved.empty());
    CHECK(sh_parse_c(context.get(),original,sizeof(original)-1,"physical.c"));
    CHECK(!engine.has_errors() && engine.size()==0 && r.file=="physical.c");
    CHECK(sh_diag_catalog_find(context.get(),"demo.note",&desc));
    engine.message("demo.note","Unexpected {0} {{literal}}","en");
    engine.message("demo.note","Inattendu {0}","fr");engine.locale("fr");
    engine.report_message("demo.note",{"token"});CHECK(engine.at(0).message=="Inattendu token");
    engine.locale("de");engine.report_message("demo.note",{"value"});CHECK(engine.at(1).message=="Unexpected value {literal}");
    CHECK(!sh_diag_message(context.get(),"en","demo.note","broken {abc}"));
    CHECK(!sh_diag_report_message(context.get(),"demo.note",nullptr,0,0,0,0,nullptr,0));
    auto policy=engine.policy();policy.maximum_reports=0;engine.policy(policy);
    engine.report("shiba.parser","hard error despite zero report budget");CHECK(engine.has_errors());
    CHECK(engine.size()==2);
    CHECK(sh_parse_c(context.get(),original,sizeof(original)-1,"physical.c"));
    policy.maximum_reports=1000;policy.minimum=SH_DIAG_FATAL;policy.warnings_as_errors=1;engine.policy(policy);
    engine.report("shiba.preprocess.warning","promoted but filtered");
    CHECK(engine.size()==0 && engine.has_errors());
    CHECK(sh_parse_c(context.get(),original,sizeof(original)-1,"physical.c"));
    policy.warnings_as_errors=0;engine.policy(policy);
    engine.report("shiba.preprocess.warning","filtered warning");
    CHECK(engine.size()==0 && !engine.has_errors());
    std::cout<<"Structured diagnostics and catalog passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
