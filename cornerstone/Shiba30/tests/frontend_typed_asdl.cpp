#include <shiba30/frontend_typed_asdl.hpp>
#include <shiba30_semantic.h>
#include <shiba30_policy.h>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
using namespace shiba30::frontend;
namespace {
sh_id add(sh_context* c,sh_tree which,const char* kind,const char* text,
          std::size_t begin,std::size_t end,std::initializer_list<sh_id> children={}){
    sh_node n{kind,text,begin,end,children.begin(),children.size()};
    auto id=sh_add(c,which,&n);assert(id!=SH_NONE);return id;
}
int parser(sh_context* c,const sh_request* r,void*){
    std::string source(static_cast<const char*>(r->data),r->size);
    if(source!="1+2"&&source!="1+t")return sh_fail(c,"test expects 1+2 or 1+t");
    auto left=add(c,SH_AST,"int","1",0,1);
    auto lf=add(c,SH_AST,"field.Number.value","",0,1,{left});
    left=add(c,SH_AST,"Number","",0,1,{lf});
    if(source.back()=='2'){
        auto right=add(c,SH_AST,"int","2",2,3);
        auto rf=add(c,SH_AST,"field.Number.value","",2,3,{right});
        auto rn=add(c,SH_AST,"Number","",2,3,{rf});
        auto a=add(c,SH_AST,"field.Add.left","",0,1,{left});
        auto b=add(c,SH_AST,"field.Add.right","",2,3,{rn});
        assert(sh_set_root(c,SH_AST,add(c,SH_AST,"Add","",0,3,{a,b})));
    }else{
        auto right=add(c,SH_AST,"bool","true",2,3);
        auto rf=add(c,SH_AST,"field.Flag.value","",2,3,{right});
        auto rn=add(c,SH_AST,"Flag","",2,3,{rf});
        auto a=add(c,SH_AST,"field.Add.left","",0,1,{left});
        auto b=add(c,SH_AST,"field.Add.right","",2,3,{rn});
        assert(sh_set_root(c,SH_AST,add(c,SH_AST,"Add","",0,3,{a,b})));
    }
    assert(sh_set_root(c,SH_CST,add(c,SH_CST,"original",source.c_str(),0,3)));
    return 1;
}
auto context(){
    std::unique_ptr<sh_context,decltype(&sh_free)> c(sh_new(),sh_free);assert(c);
    assert(sh_register(c.get(),SH_LANGUAGE,"expr",parser,nullptr));
    assert(sh_set_language(c.get(),"expr"));
    return c;
}
sh_options opts(bool no_scripts=false){
    sh_options o{};o.target="ast";o.format="json";o.sink="memory";o.no_preprocess=1;o.no_scripts=no_scripts;
    return o;
}
std::string compile_error(sh_context* c){const auto* e=sh_error(c);return e?e:"";}
}
int main(int argc,char** argv){
    assert(argc==5);
    std::ifstream script(argv[3],std::ios::binary);
    assert(script);
    asdl_typed_options options;
    options.executable=argv[1];options.schema_path=argv[2];options.root_type="expr";
    options.script.assign(std::istreambuf_iterator<char>(script),{});options.stdlib=argv[4];
    auto model=asdl_typed_model("typed.expr",options);
    {
        auto c=context();assert(model(c.get()));
        auto o=opts();if(!sh_compile(c.get(),"1+2",3,"expr.txt",&o)){
            std::cerr<<compile_error(c.get())<<'\n';return 1;
        }
        assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED);
        sh_semantic_type type{};
        assert(sh_semantic_type_at(c.get(),sh_root(c.get(),SH_AST),&type));
        assert(std::string(type.spelling)=="integer");
        assert(!sh_compile(c.get(),"1+t",3,"bad.txt",&o));
        assert(sh_semantic_status(c.get())==SH_SEMANTIC_INVALID);
    }
    std::vector<asdl_origin> map;
    options.on_transformed=[&](const auto& origins){map=origins;};
    auto transform=asdl_transform(options);
    {
        auto c=context();assert(model(c.get())&&transform(c.get()));
        auto o=opts();if(!sh_compile(c.get(),"1+2",3,"expr.txt",&o)){
            std::cerr<<compile_error(c.get())<<'\n';return 1;
        }
        sh_node n{};auto root=sh_root(c.get(),SH_AST);
        assert(sh_get(c.get(),SH_AST,root,&n));
        assert(std::string(n.kind)=="Number"&&n.begin==0&&n.end==3&&n.count==1);
        auto wrapper=n.children[0];assert(sh_get(c.get(),SH_AST,wrapper,&n));
        auto leaf=n.children[0];assert(sh_get(c.get(),SH_AST,leaf,&n));
        assert(std::string(n.text)=="3"&&n.begin==0&&n.end==3);
        assert(map.size()==3&&map.back().new_id==root&&map.back().old_id!=root);
        assert(sh_get(c.get(),SH_AST,map.back().old_id,&n)&&std::string(n.kind)=="Add");
        assert(sh_get(c.get(),SH_CST,sh_root(c.get(),SH_CST),&n)&&std::string(n.text)=="1+2");
        assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED);
        sh_semantic_type t{};assert(sh_semantic_type_at(c.get(),root,&t)&&std::string(t.spelling)=="integer");
    }
    {
        auto c=context();assert(model(c.get()));
        auto o=opts(true);assert(!sh_compile(c.get(),"1+2",3,"disabled.txt",&o));
    }
    {
        auto c=context();auto p=sh_restricted_policy();assert(sh_set_policy(c.get(),&p));
        assert(!model(c.get()));
        assert(!transform(c.get()));
    }
    // A type-changing rewrite must fail before publishing an AST replacement.
    {
        options.script=options.script.substr(0,options.script.rfind("return {model="))+
            "return {model=model,transform=function(n) return asdl.make('expr','Flag',{value=true},n) end}";
        options.on_transformed={};auto bad=asdl_transform(options);
        auto c=context();assert(model(c.get())&&bad(c.get()));
        auto o=opts();assert(!sh_compile(c.get(),"1+2",3,"bad-transform.txt",&o));
        assert(compile_error(c.get()).find("typed transform changed semantic root type")!=std::string::npos);
    }
    std::cout<<"Shiba30 native typed ASDL model and actual ASDL rewrite passed\n";
}
