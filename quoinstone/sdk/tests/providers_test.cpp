#include <quoinstone/latex.hpp>
#include <quoinstone/tex_c.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace quoinstone;
static void check(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
static int visit(void *user,const quointex_v1_node *n){
    auto *seen=static_cast<int*>(user);
    if(n->kind&&n->text&&n->file)++*seen;
    return 1;
}
static void diagnostic(void *user,const char *code,const char *severity,const char *message){
    if(code&&severity&&message)++*static_cast<int*>(user);
}
static int output(void *user,const quointex_v1_document_view *d,quointex_v1_format f,
                  size_t *pages,quointex_v1_write write,void *writer){
    if(f!=QUOINTEX_V1_TEXT||quointex_v1_document_visit(d,visit,user)!=QUOINTEX_V1_OK)return 0;
    *pages=1;
    return write(writer,"custom\0bytes",12);
}
static int stop_visit(void *,const quointex_v1_node *){return 0;}
static int invalid_write(void *,const quointex_v1_document_view *,quointex_v1_format,
                         size_t *,quointex_v1_write write,void *writer){
    write(writer,nullptr,1);
    return 1; // Ignoring a writer failure must still fail compilation.
}
int main(){
    using namespace document;
    try{
        auto e=latex::make_engine();
        std::string called;
        e.register_manifest_package("package dep@1\n",[&](Compiler& c){called+="d";c.define_node("depfn","strong",1);},true);
        e.register_manifest_package("package main@1\nrequires dep@1\n",[&](Compiler&){called+="m";},false);
        e.select_package_version("main","1");
        Options o;o.format=Format::text;
        const std::string source="\\documentclass{article}\\usepackage{main}\\begin{document}\\depfn{hello}\\end{document}";
        auto fail=e.compile(source,o);
        check(!fail&&called.empty(),"unapproved package ran a callback");
        e.approve_manifest_package("main","1");
        auto ok=e.compile(source,o);
        check(bool(ok)&&called=="dm"&&ok.bytes.find("hello")!=std::string::npos,"manifest dependency did not install before dependent");
        bool dependency_edge=false;
        for(auto parent:ok.document.dependencies.nodes())if(ok.document.dependencies.node(parent)=="package:main@1")
            for(auto child:ok.document.dependencies.successors(parent))
                dependency_edge|=ok.document.dependencies.node(child)=="package:dep@1";
        check(dependency_edge,"manifest dependency edge missing");
        // Package callback registration and its side effects occur in a fresh session.
        auto repeated=e.compile(source,o);
        check(bool(repeated)&&called=="dmdm","package session leaked");
        e.register_manifest_package("package dep@2\n",[](Compiler&){},true);
        e.select_package_version("dep","2");
        auto conflict=e.compile(source,o);
        check(!conflict&&called=="dmdm","pinned dependency conflict ran loader");
        e.select_package_version("dep","1");

        o.output_provider=[](const Document& d,const Options&,size_t* pages){*pages=2;return d.root.kind;};
        auto custom=e.compile(source,o);
        check(bool(custom)&&custom.pages==2&&custom.bytes=="document","output provider unused");
        o.output_provider={};
        o.format=Format::pdf;
        int laid_out=0;
        o.layout_provider=[&](const Document&,const Options&){++laid_out;return DisplayIR{{DisplayPage{612,792,{}}}};};
        auto pdf=e.compile(source,o);
        check(bool(pdf)&&pdf.pages==1&&laid_out==1&&pdf.bytes.rfind("%PDF",0)==0,"layout provider unused");
        o.layout_provider=[](const Document&,const Options&){return DisplayIR{};};
        check(!e.compile(source,o),"invalid layout provider accepted");
        o.layout_provider={};
        bool font_called=false;
        o.font_provider=[&](bool,bool,bool)->std::string{font_called=true;throw std::runtime_error("test font provider");};
        check(!e.compile(source,o)&&font_called,"font provider bypassed");
        quointex_v1_engine* engine=nullptr;quointex_v1_options* opts=nullptr;quointex_v1_result* result=nullptr;
        check(quointex_v1_engine_create(&engine)==QUOINTEX_V1_OK,"create engine");
        check(quointex_v1_options_create(&opts)==QUOINTEX_V1_OK,"create options");
        check(quointex_v1_options_set_format(opts,QUOINTEX_V1_TEXT)==QUOINTEX_V1_OK,"set text");
        int seen=0;
        check(quointex_v1_options_set_output_provider(opts,output,&seen)==QUOINTEX_V1_OK,"set C provider");
        const char plain[]="Hello\\bye";
        check(quointex_v1_compile_with_options(engine,plain,sizeof plain-1,opts,&result)==QUOINTEX_V1_OK,"C compile");
        check(seen>0&&quointex_v1_result_pages(result)==1&&quointex_v1_result_size(result)==12&&
              std::memcmp(quointex_v1_result_bytes(result),"custom\0bytes",12)==0,"C callback bytes");
        int count=0;
        check(quointex_v1_result_visit(result,visit,&count)==QUOINTEX_V1_OK&&count==seen,"C tree visitor");
        check(quointex_v1_result_visit(result,stop_visit,nullptr)==QUOINTEX_V1_COMPILE_ERROR,"C visitor cancellation");
        check(quointex_v1_result_visit(result,nullptr,nullptr)==QUOINTEX_V1_INVALID_ARGUMENT,"C null visitor");
        quointex_v1_result_destroy(result);result=nullptr;
        check(quointex_v1_options_set_output_provider(opts,invalid_write,nullptr)==QUOINTEX_V1_OK,"set failing provider");
        check(quointex_v1_compile_with_options(engine,plain,sizeof plain-1,opts,&result)==QUOINTEX_V1_COMPILE_ERROR&&result,
              "ignored writer failure accepted");
        quointex_v1_result_destroy(result);result=nullptr;
        check(quointex_v1_options_set_output_provider(opts,nullptr,nullptr)==QUOINTEX_V1_OK,"clear provider");
        check(quointex_v1_compile_with_options(engine,plain,sizeof plain-1,opts,&result)==QUOINTEX_V1_OK&&
              quointex_v1_result_size(result)>0,"cleared provider not restored");
        quointex_v1_result_destroy(result);result=nullptr;
        int diagnostics=0;
        check(quointex_v1_options_set_diagnostic_sink(opts,diagnostic,&diagnostics)==QUOINTEX_V1_OK,"set C diagnostic sink");
        const char broken[]="\\undefinedcommand";
        check(quointex_v1_compile_with_options(engine,broken,sizeof broken-1,opts,&result)==QUOINTEX_V1_COMPILE_ERROR,"C invalid input");
        check(diagnostics>0&&quointex_v1_result_diagnostic_count(result)>0,"C diagnostic sink not called");
        const char *code,*severity,*message;
        check(quointex_v1_result_diagnostic_at(result,0,&code,&severity,&message)==QUOINTEX_V1_OK&&code&&severity&&message,
              "C diagnostic accessor");
        quointex_v1_result_destroy(result);quointex_v1_options_destroy(opts);quointex_v1_engine_destroy(engine);
        std::cout<<"manifest packages, provider dispatch and C ABI passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
