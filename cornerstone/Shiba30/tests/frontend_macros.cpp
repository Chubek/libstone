#include <shiba30/frontend_macros.hpp>
#include <shiba30_diag.h>
#include <shiba30_semantic.h>
#include <cassert>
#include <memory>
#include <string>
using namespace shiba30::frontend;
static int parser(sh_context*c,const sh_request*r,void*) {
    // All non-whitespace bytes become nodes to demonstrate mapped offsets.
    std::vector<sh_id> children;
    auto s=std::string_view(static_cast<const char*>(r->data),r->size);
    for(std::size_t i=0;i<s.size();++i) if(s[i]!='\n'&&s[i]!=' ') {
        char text[2]{s[i],0}; sh_node n{"token",text,i,i+1,nullptr,0};
        auto id=sh_add(c,SH_AST,&n);if(id==SH_NONE)return 0;children.push_back(id);
    }
    sh_node root{"unit","",0,s.size(),children.data(),children.size()};
    return sh_set_root(c,SH_AST,sh_add(c,SH_AST,&root));
}
static sh_semantic_state semantics(sh_context*c,void*) {
    for(sh_id i=0;i<sh_count(c,SH_AST);++i) {
        sh_node n{};if(!sh_get(c,SH_AST,i,&n))return SH_SEMANTIC_INVALID;
        if(std::string_view(n.kind)=="token" && (std::string_view(n.text)=="a" || std::string_view(n.text)=="b")) {
            if(!sh_semantic_emit(c,i,"test.mapped",n.text,1))return SH_SEMANTIC_INVALID;
        }
    }
    return SH_SEMANTIC_CHECKED;
}
static int fake_map(sh_context*c,const sh_request*r,void*) {
    if(!sh_prepare_map(c,0,1,0))return 0;
    return r->write(r->writer,"z",1);
}
int main() {
    token_macros m;
    m.add("dup",[](const token_invocation &r,token_macro_context&){return std::string(r.body)+std::string(r.body);});
    m.add("unique",[](const token_invocation&,token_macro_context&ctx){return ctx.gensym("v");});
    m.add("loop",[](const token_invocation&,token_macro_context&){return std::string("loop!()");});
    auto map=m.prepare("a dup!(b)");
    assert(map.text=="a bb"&&map.maps.size()==1&&map.maps[0].end==2);
    assert(m.prepare("\"dup!(x)\" /* dup!(q) */ // dup!(q)\ndup!(z)").text==
           "\"dup!(x)\" /* dup!(q) */ // dup!(q)\nzz");
    assert(m.prepare("dup!(dup!(x))").text=="xxxx");
    assert(m.prepare("123dup!(x) .1dup!(x) 1e+dup!(x) 1'2dup!(x) dup!(z)").text==
           "123dup!(x) .1dup!(x) 1e+dup!(x) 1'2dup!(x) zz");
    auto names=m.prepare("__shiba_v_0 unique!() unique!()").text;
    assert(names=="__shiba_v_0 __shiba_v_1 __shiba_v_2");
    for(auto invalid:{"dup!([)]","dup!(x","loop!()"}) {
        bool threw=false;try{m.prepare(invalid);}catch(...){threw=true;}assert(threw);
    }
    auto c=std::unique_ptr<sh_context,decltype(&sh_free)>(sh_new(),sh_free);
    assert(sh_register(c.get(),SH_LANGUAGE,"tokens",parser,nullptr));
    assert(sh_set_language(c.get(),"tokens"));
    assert(sh_semantic_register(c.get(),"tokens",semantics,nullptr));
    assert(sh_semantic_select(c.get(),"tokens"));
    assert(m.install(c.get()));
    sh_diag_policy policy{}; assert(sh_diag_get_policy(c.get(),&policy)); policy.deduplicate=0; assert(sh_diag_set_policy(c.get(),&policy));
    sh_options o{};o.sink="memory";
    std::string original="a dup!(b)";
    assert(sh_compile(c.get(),original.data(),original.size(),"original.txt",&o));
    assert(sh_diag_count(c.get())==3);
    sh_diag_record d{};
    assert(sh_diag_at(c.get(),0,&d)&&d.has_span&&d.begin==0&&d.end==1);
    assert(sh_diag_at(c.get(),1,&d)&&!d.has_span);
    assert(sh_diag_at(c.get(),2,&d)&&!d.has_span);
    assert(sh_register(c.get(),SH_PREPARE,"bad",fake_map,nullptr));
    assert(sh_set_preparer(c.get(),"bad"));
    assert(!sh_compile(c.get(),"x",1,"original.txt",&o));
    assert(sh_diag_has_errors(c.get()));
    assert(!sh_prepare_map(c.get(),0,1,0));
    assert(sh_set_preparer(c.get(),"c23"));
}
