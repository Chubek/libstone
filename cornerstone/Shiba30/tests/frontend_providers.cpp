#include <shiba30/frontend_providers.hpp>
#include <shiba30/frontend.hpp>
#include <shiba30_diag.h>
#include <shiba30_policy.h>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>
using namespace shiba30::frontend;
namespace {
const std::string source="foo:bar";
const std::string schema="module Pair { pair = Pair(identifier left, identifier right) }";
const char *good_wire="SHIBA30-TREE/1\nAST\nN\tword\t0\t3\t666f6f\t-\nN\tword\t4\t7\t626172\t-\nN\tpair\t0\t7\t-\t0,1\nR\t2\n";
const char *schema_wire="SHIBA30-TREE/1\nAST\nN\tidentifier\t0\t3\t666f6f\t-\nN\tfield.Pair.left\t0\t3\t-\t0\nN\tidentifier\t4\t7\t626172\t-\nN\tfield.Pair.right\t4\t7\t-\t2\nN\tPair\t0\t7\t-\t1,3\nR\t4\n";
using context=std::unique_ptr<sh_context,decltype(&sh_free)>;
context fresh(const provider_install &install) {
    context ctx(sh_new(),sh_free);
    assert(ctx&&install(ctx.get()));
    assert(sh_set_semantic_analysis(ctx.get(),0));
    return ctx;
}
bool compile(sh_context *ctx,const std::string &text){
    sh_options o{};o.target="ast";o.format="json";o.sink="memory";o.no_preprocess=1;o.no_scripts=1;
    return sh_compile(ctx,text.data(),text.size(),"pair.txt",&o);
}
void pair_test(const provider_install &install,bool lossless=false){
    auto ctx=fresh(install);
    if(!compile(ctx.get(),source)){std::cerr<<sh_error(ctx.get())<<"\n";assert(false);}
    for(auto which:{SH_AST,SH_CST}){
        sh_node root{},word{};
        assert(sh_get(ctx.get(),which,sh_root(ctx.get(),which),&root));
        const bool gaps=lossless&&which==SH_CST;
        assert(std::string(root.kind)=="pair"&&root.count==(gaps?3u:2u)&&root.begin==0&&root.end==7);
        assert(sh_get(ctx.get(),which,root.children[0],&word));
        assert(std::string(word.kind)=="word"&&std::string(word.text)=="foo"&&word.begin==0&&word.end==3);
        if(gaps){
            assert(sh_get(ctx.get(),which,root.children[1],&word));
            assert(std::string(word.kind)=="tria.raw"&&std::string(word.text)==":"&&word.begin==3&&word.end==4);
        }
        assert(sh_get(ctx.get(),which,root.children[gaps?2:1],&word));
        assert(std::string(word.text)=="bar"&&word.begin==4&&word.end==7);
    }
    assert(!compile(ctx.get(),"foo:"));
    assert(sh_root(ctx.get(),SH_AST)==SH_NONE);
    assert(compile(ctx.get(),source));
}
void fail_test(const provider_install &install){
    auto ctx=fresh(install);
    assert(!compile(ctx.get(),source));
    assert(sh_root(ctx.get(),SH_AST)==SH_NONE);
    assert(sh_root(ctx.get(),SH_CST)==SH_NONE);
    assert(sh_error(ctx.get())&&std::strlen(sh_error(ctx.get())));
}
int wire_mode(const std::string &mode){
    if(mode=="--sharing")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t3\t666f6f\t-\nN\tpair\t0\t7\t-\t0,0\nR\t1\n";
    else if(mode=="--span")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t8\t-\t-\nR\t0\n";
    else if(mode=="--unreachable")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t3\t-\t-\nN\tword\t4\t7\t-\t-\nR\t1\n";
    else if(mode=="--child-span")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t3\t-\t-\nN\tpair\t1\t7\t-\t0\nR\t1\n";
    else if(mode=="--utf8")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t3\tc080\t-\nR\t0\n";
    else if(mode=="--nul")std::cout<<"SHIBA30-TREE/1\nAST\nN\tword\t0\t3\t610062\t-\nR\t0\n";
    else if(mode=="--bad-cst")std::cout<<good_wire<<"CST\nN\tbad!\t0\t7\t-\t-\nR\t0\n";
    else if(mode=="--schema")std::cout<<schema_wire;
    else if(mode=="--seq")std::cout<<"SHIBA30-TREE/1\nAST\nN\tfield.Entry.label\t0\t0\t-\t-\n"
        "N\tidentifier\t0\t3\t666f6f\t-\nN\tidentifier\t4\t7\t626172\t-\n"
        "N\tfield.Entry.names\t0\t7\t-\t1,2\nN\tuint\t0\t0\t32\t-\n"
        "N\tfield.Entry.count\t0\t0\t-\t4\nN\tEntry\t0\t7\t-\t0,3,5\nR\t6\n";

    else if(mode=="--schema-bad"){
        std::string s=schema_wire;
        s.replace(s.find("666f6f"),6,"313233");std::cout<<s;
    }else if(mode=="--cst")std::cout<<good_wire<<"CST\nN\tspan\t0\t7\t-\t-\nR\t0\n";
    else if(mode=="--flood")std::cout<<std::string(65536,'x');
    else if(mode=="--timeout")std::this_thread::sleep_for(std::chrono::seconds(3));
    else if(mode=="--error"){std::cerr<<"test parser rejection";return 7;}
    else if(mode=="--bad")std::cout<<"{junk}";
    else return 99;
    return 0;
}
}
int main(int argc,char **argv){
    if(argc==2)return wire_mode(argv[1]);
    assert(argc==5);
    {
        auto register_pair = []{
            auto r=core_registry();
            r.add_service({"pair.parser",role::parser,{},
                tria_parser("pair.profile","pair = word ':' word; word = [a-z]+;")});
            profile p;p.name="pair";p.base="ShibaCore";
            p.services[role::parser]="pair.parser";
            p.preprocess=preprocessing::none;p.semantic_default=false;
            r.add_profile(std::move(p));r.validate();
            return r;
        };
        auto result=register_pair().compile("pair",source,"pair.txt");
        assert(result.ok()&&result.semantic_status()==SH_SEMANTIC_NOT_RUN);
        assert(result.tree().find("word").size()==2);
        // Translation retains the parser's captured grammar even after the
        // short-lived registry is gone. Re-run the native context.
        assert(compile(result.native(),source));
        auto rejected=register_pair().compile("pair","foo:","pair.txt");
        assert(!rejected.ok()&&rejected.diagnostics().has_errors());
    }
    pair_test(tria_parser("tria.test","pair = word ':' word; word = [a-z]+;"),true);
    {
        auto parser=tria_parser("tria.policy","pair = word ':' word; word = [a-z]+;");
        context ctx(sh_new(),sh_free);
        auto policy=sh_default_policy();
        policy.tree_nodes=2;
        assert(ctx && sh_set_policy(ctx.get(),&policy) && parser(ctx.get()));
        assert(sh_set_semantic_analysis(ctx.get(),0));
        assert(!compile(ctx.get(),source));
        assert(std::strstr(sh_error(ctx.get()),"Tria tree node limit exceeded"));
        assert(sh_root(ctx.get(),SH_AST)==SH_NONE && sh_root(ctx.get(),SH_CST)==SH_NONE);
    }
    {
        auto parser=tria_parser("tria.policy.text","pair = word ':' word; word = [a-z]+;");
        context ctx(sh_new(),sh_free);
        auto policy=sh_default_policy();
        policy.output_bytes=5;
        assert(ctx && sh_set_policy(ctx.get(),&policy) && parser(ctx.get()));
        assert(sh_set_semantic_analysis(ctx.get(),0));
        assert(!compile(ctx.get(),source));
        assert(std::strstr(sh_error(ctx.get()),"Tria text limit exceeded"));
        assert(sh_root(ctx.get(),SH_AST)==SH_NONE && sh_root(ctx.get(),SH_CST)==SH_NONE);
    }
    pair_test(aurocks_parser("aurocks.test",argv[1]));
    pair_test(neotmg_parser("neotmg.test",argv[2],argv[3],argv[4]));
    bool invalid=false;
    try{(void)tria_parser("bad","bad =");}catch(const std::invalid_argument &){invalid=true;}
    assert(invalid);
    for(const char *arg:{"--sharing","--span","--unreachable","--child-span",
                         "--utf8","--nul","--bad-cst","--bad","--error"}){
        fail_test(process_parser("process",{argv[0],arg}));
    }
    {
        provider_limits small;small.depth=1;
        fail_test(process_parser("process",{argv[0],"--cst"},small));
        small.depth=256;small.nodes=2;
        fail_test(process_parser("process",{argv[0],"--cst"},small));
        small.nodes=100000;small.input_bytes=3;
        fail_test(process_parser("process",{argv[0],"--cst"},small));
    }
    invalid=false;
    try{(void)neotmg_parser("neo",argv[2],"");}catch(const std::invalid_argument &){invalid=true;}
    assert(invalid);
    provider_limits limits;limits.timeout=std::chrono::milliseconds(80);
    auto start=std::chrono::steady_clock::now();
    fail_test(process_parser("process",{argv[0],"--timeout"},limits));
    assert(std::chrono::steady_clock::now()-start<std::chrono::seconds(2));
    limits.output_bytes=512;
    fail_test(process_parser("process",{argv[0],"--flood"},limits));
    {
        auto parser=process_parser("process",{argv[0],"--cst"});
        auto ctx=fresh(parser);assert(compile(ctx.get(),source));
        sh_node root{};
        assert(sh_get(ctx.get(),SH_CST,sh_root(ctx.get(),SH_CST),&root));
        assert(std::string(root.kind)=="span"&&root.count==0);
    }
    auto validate=asdl_contract(schema,"pair");
    {
        auto parser=process_parser("schema",{argv[0],"--schema"});
        auto ctx=fresh(parser);assert(validate(ctx.get()));
        if(!compile(ctx.get(),source)){std::cerr<<sh_error(ctx.get())<<"\n";assert(false);}
        std::string error;assert(validate_asdl(ctx.get(),schema,"pair",error)&&error.empty());
        assert(sh_rewrite(ctx.get(),0,"identifier","123"));
        assert(!validate_asdl(ctx.get(),schema,"pair",error)&&!error.empty());
    }
    {
        auto parser=process_parser("schema",{argv[0],"--schema-bad"});
        auto ctx=fresh(parser);assert(validate(ctx.get()));
        assert(!compile(ctx.get(),source));
    }
    {
        const std::string sequence_schema="module Seq { entry = Entry(identifier? label, identifier+ names) attributes (uint count) }";
        auto parser=process_parser("schema",{argv[0],"--seq"});
        auto sequence=asdl_contract(sequence_schema,"entry");
        auto ctx=fresh(parser);assert(sequence(ctx.get()));
        assert(compile(ctx.get(),source));
        std::string error;assert(validate_asdl(ctx.get(),sequence_schema,"entry",error));
    }
    invalid=false;
    try{(void)asdl_contract("module M { x = X(port p) }","x");}catch(const std::exception &){invalid=true;}
    assert(invalid);
    std::cout<<"Tria, Aurocks, NeoTMG, process protocol and ASDL tests passed\n";
}
