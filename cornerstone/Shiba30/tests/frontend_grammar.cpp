#include <shiba30/frontend_grammar.hpp>
#include <shiba30/frontend.hpp>
#include <shiba30/frontend_hygiene.hpp>
#include <cassert>
#include <iostream>
using namespace shiba30::frontend;

template<class F> void rejects(F&& f){
    bool failed=false;try{f();}catch(const std::invalid_argument&){failed=true;}assert(failed);
}
std::string leaf_text(const sh_context* c,sh_tree which,sh_id id){
    sh_node n{};assert(sh_get(c,which,id,&n));
    if(n.count==0)return n.text;
    std::string out;for(size_t i=0;i<n.count;++i)out+=leaf_text(c,which,n.children[i]);return out;
}
void hygiene(){
    auto r=language_neutral_registry();
    r.add_service({"hygiene.parser",role::parser,{},[](sh_context* c){
        return sh_register(c,SH_LANGUAGE,"hygiene",[](sh_context* c,const sh_request*,void*)->int{
            sh_node a{"binder","a",0,1,nullptr,0},b{"binder","b",0,1,nullptr,0},ref{"reference","a",0,1,nullptr,0};
            sh_id children[]{sh_add(c,SH_AST,&a),sh_add(c,SH_AST,&b),sh_add(c,SH_AST,&ref)};
            sh_node root{"program","",0,1,children,3};
            return sh_set_root(c,SH_AST,sh_add(c,SH_AST,&root));
        },nullptr)&&sh_set_language(c,"hygiene");
    }});
    r.add_service({"hygiene.model",role::semantic,{"hygiene.parser"},[](sh_context* c){
        return sh_semantic_register(c,"hygiene",[](sh_context* c,void*){
            sh_node root{},ref{};
            if(!sh_get(c,SH_AST,sh_root(c,SH_AST),&root)||root.count!=3||
               !sh_get(c,SH_AST,root.children[2],&ref))return SH_SEMANTIC_INVALID;
            auto id=root.children[std::string(ref.text)=="a"?0:1];
            return sh_semantic_publish_declaration(c,root.children[2],id)?
                SH_SEMANTIC_CHECKED:SH_SEMANTIC_INVALID;
        },nullptr)&&sh_semantic_select(c,"hygiene");
    }});
    profile p;p.name="hygiene";p.base="ShibaCore";p.preprocess=preprocessing::none;
    p.services={{role::parser,"hygiene.parser"},{role::semantic,"hygiene.model"}};
    r.add_profile(std::move(p));r.validate();
    auto t=r.compile("hygiene","a","example");assert(t.ok());
    binding_hygiene guard(t.native());assert(guard.bindings().size()==1);guard.verify(t.native());
    sh_node original{};
    assert(sh_get(t.native(),SH_AST,sh_root(t.native(),SH_AST),&original));
    auto binder=original.children[0], other=original.children[1];
    bool invalid=false;
    try{guard.replace_identity(binder,other);}catch(const std::runtime_error&){invalid=true;}
    assert(invalid); // Existing identities cannot masquerade as structural clones.
    sh_node clone_node{};assert(sh_get(t.native(),SH_AST,binder,&clone_node));
    auto clone=sh_add(t.native(),SH_AST,&clone_node);assert(clone!=SH_NONE);
    assert(sh_semantic_analyze(t.native()));
    guard.replace_identity(binder,clone);
    invalid=false;
    try{guard.verify(t.native());}catch(const std::runtime_error&){invalid=true;}
    assert(invalid); // A declared replacement must actually be reachable.
    // Change the spelled reference from a to the visible binder b. A fresh
    // name alone could not detect this semantic capture; the identity guard does.
    binding_hygiene capture_guard(t.native());
    sh_node root{};
    assert(sh_get(t.native(),SH_AST,sh_root(t.native(),SH_AST),&root));
    assert(sh_rewrite(t.native(),root.children[2],"reference","b"));
    assert(sh_semantic_analyze(t.native()));
    bool failed=false;try{capture_guard.verify(t.native());}catch(const std::runtime_error&){failed=true;}
    assert(failed);
}
int main(){
    tria_grammar_registry g;
    g.add({"base", "atom = [0-9]+; # comment ;\nexpr = atom;",{},{}});
    g.add({"more", "expr = atom ('+' atom)*; entry = ' ' expr ';' ' ';",{"base"},{"expr"}});
    auto composed=g.compose("more","entry");
    assert(composed.start=="entry"&&composed.rule_origins.at("atom")=="base"&&
          composed.rule_origins.at("expr")=="more");
    auto install=g.parser("calc","more","entry");
    auto r=language_neutral_registry();
    r.add_service({"calc.parser",role::parser,{},install});
    profile p;p.name="calc";p.base="ShibaCore";p.preprocess=preprocessing::none;
    p.services[role::parser]="calc.parser";r.add_profile(std::move(p));r.validate();
    std::string input=" 12+3; ";
    auto t=r.compile("calc",input,"input.calc");
    assert(t.ok());
    assert(leaf_text(t.native(),SH_CST,sh_root(t.native(),SH_CST))==input);
    assert(leaf_text(t.native(),SH_AST,sh_root(t.native(),SH_AST))=="123");
    assert(sh_count(t.native(),SH_CST)>sh_count(t.native(),SH_AST));

    tria_grammar_registry bad;
    bad.add({"base", "x = ';#'; y = [;#]+;",{},{}});
    auto raw=bad.compose("base");assert(raw.rule_origins.size()==2);
    rejects([&]{bad.add({"dup", "x='a'; x='b';",{}, {}});});
    bad.add({"conflict", "x='b';",{"base"},{}});
    rejects([&]{bad.compose("conflict");});
    bad.add({"unused", "z='z';",{"base"},{"x"}});
    rejects([&]{bad.compose("unused");});
    bad.add({"cycle_a","a='a';",{"cycle_b"},{}});
    bad.add({"cycle_b","b='b';",{"cycle_a"},{}});
    rejects([&]{bad.compose("cycle_a");});
    bad.add({"unknown","c='c';",{"absent"},{}});
    rejects([&]{bad.compose("unknown");});
    bad.add({"left","l=x;",{"base"},{}});
    bad.add({"right","r=y;",{"base"},{}});
    bad.add({"diamond","d=l r;",{"left","right"},{}});
    assert(bad.compose("diamond").rule_origins.size()==5);
    bad.add({"aoverride","x='a';",{"base"},{"x"}});
    bad.add({"boverride","x='b';",{"base"},{"x"}});
    bad.add({"ambiguous","d=x;",{"aoverride","boverride"},{}});
    rejects([&]{bad.compose("ambiguous");});
    hygiene();
    std::cout<<"grammar composition, lossless CST and binding identity guard passed\n";
}
