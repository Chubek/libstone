#include <shiba30/frontend.hpp>
#include <shiba30/frontend_extensions.hpp>
#include <shiba30_diag.h>
#include <cassert>
#include <iostream>
#include <memory>
#include <string>

using namespace shiba30;
using namespace shiba30::frontend;

namespace {
using context = std::unique_ptr<sh_context, decltype(&sh_free)>;
context make_context() {
    context c(sh_new(), sh_free);
    assert(c);
    return c;
}
bool compile(sh_context* c, std::string_view input) {
    sh_options o{};
    o.no_preprocess = 1;
    o.target = "ast";
    o.format = "json";
    o.sink = "memory";
    return sh_compile(c,input.data(),input.size(),"extension.c",&o);
}
void ok(sh_context* c, std::string_view input) {
    if (!compile(c,input)) {
        std::cerr << "unexpected compile failure: " << sh_error(c) << '\n';
        std::abort();
    }
}
void bad(sh_context* c, std::string_view input, std::string_view reason) {
    if (compile(c,input)) {
        std::cerr << "unexpected compile success: " << input << '\n';
        std::abort();
    }
    const std::string why = sh_error(c);
    if (why.find(reason)==std::string::npos) {
        std::cerr << "expected " << reason << "; got " << why << '\n';
        std::abort();
    }
}
void atx(sh_context* c, sh_slot slot, const char* label, const char* keyword,
         const char* grammar, int priority = 0, std::size_t max_tokens=0) {
    sh_atx_spec rule{slot,label,grammar,keyword,priority,max_tokens};
    if (!sh_atx_register(c,&rule)) {
        std::cerr << "cannot register " << label << ": " << sh_error(c) << '\n';
        std::abort();
    }
}
void compositional_ast() {
    auto c=make_context();
    atx(c.get(),SH_STATEMENT,"unless","unless",
        "Unless = 'unless' '(' '@expression' ')' '@statement';");
    atx(c.get(),SH_PRIMARY,"identity","identity",
        "Identity = 'identity' '(' '@expression' ')';");
    ok(c.get(),"int f(int x) { unless (identity(x + 2 * 3)) { return x; } return 0; }");
    shiba30::translation t(c.get());
    auto id=t.find("unless").at(0);
    const auto n=t.get(id);
    assert(n.children.size()==5);
    assert(t.get(n.children[2]).kind=="identity");
    assert(t.get(n.children[4]).kind=="compound");
    const auto expression=t.get(t.get(n.children[2]).children[2]);
    assert(expression.kind=="binary" && expression.text=="+");
    assert(t.get(expression.children[1]).text=="*");
    assert(t.find("unless",SH_CST).size()==1);
    // Speculation leaves no unreachable candidate nodes or diagnostic reports.
    std::size_t reached=0;
    t.walk([&](auto,const auto&,auto){++reached;});
    assert(reached==t.count());
    // Global declaration slots and type slots use native C parsing.
    atx(c.get(),SH_DECLARATION,"alias-wrapper","alias_wrapper",
        "Alias = 'alias_wrapper' '(' '@declaration' ')';");
    atx(c.get(),SH_PRIMARY,"size-of-type","size_of_type",
        "Size = 'size_of_type' '(' '@type' ')';");
    ok(c.get(),"alias_wrapper(typedef int my_type;) my_type f(void) { return size_of_type(my_type*); }");
    assert(t.find("alias-wrapper").size()==1);
    assert(t.find("typedef").size()==1);
    assert(t.find("size-of-type").size()==1);
}
void rollback_and_limits() {
    auto c=make_context();
    atx(c.get(),SH_STATEMENT,"longer","choose",
        "Longer = 'choose' '(' '@declaration' ')' 'extra';",8);
    atx(c.get(),SH_STATEMENT,"fallback","choose",
        "Fallback = 'choose' '(' '@id' ')' ';';",2);
    // speculative declaration parser fails; fallback succeeds and no hard
    // diagnostic is leaked. The AST only contains committed leaves.
    ok(c.get(),"void f(void) { choose(x); }");
    shiba30::translation t(c.get()); assert(t.find("fallback").size()==1);
    assert(!sh_diag_has_errors(c.get()));
    // Successful speculative declaration insertion must rollback when its
    // suffix fails, even though a typedef has already changed scopes.
    atx(c.get(),SH_STATEMENT,"fallback-typedef","choose",
        "FallbackTypedef = 'choose' '(' 'typedef' '@id' '@id' ';' ')' ';';",4);
    ok(c.get(),"void f(void) { choose(typedef int T;); T = 1; }");
    assert(t.find("fallback-typedef").size()==1);
    assert(!sh_diag_has_errors(c.get()));
    assert(t.find("assignment").size()==1); // T remained an ordinary identifier
    bad(c.get(),"void f(void) { choose(1); }","expected ATX");
    auto bounded=make_context();
    atx(bounded.get(),SH_STATEMENT,"bounded","check",
        "Check = 'check' '(' '@expression' ')' ';';",0,7);
    ok(bounded.get(),"void f(void) { check(1+2); }");
    bad(bounded.get(),"void f(void) { check(1+2+3); }","expected ATX");
    // Prevent left recursion through an extension which starts with an
    // embedded parser, instead of consuming lexical prefix first.
    sh_atx_spec invalid{SH_PRIMARY,"bad","Bad = '@expression' '!';",nullptr,0,0};
    assert(!sh_atx_register(bounded.get(),&invalid));
    assert(std::string(sh_error(bounded.get())).find("lexical prefix")!=std::string::npos);
}
void desugar_and_meta() {
    ppx_registry pp;
    auto c=make_context();
    register_ppx_envelope(c.get());
    atx(c.get(),SH_STATEMENT,"unless","unless",
        "Unless = 'unless' '(' '@expression' ')' '@statement';");
    pp.on_node("unless",[](ast_builder& b, sh_id,const node& n) {
        assert(n.children.size()==5);
        auto condition=b.add("unary","!",{n.children[2]});
        return b.make("if","",{condition,n.children[4]});
    });
    pp.on_extension("twice",[](ast_builder& b,const ppx_invocation& x) {
        if (!x.payload) throw error("twice requires expression");
        return b.make("binary","+",{*x.payload,b.clone(*x.payload)});
    });
    pp.on_meta("incr",[](meta::Syntax syntax,meta::ExpansionContext&) {
        return ast_builder::form("binary","+",{std::move(syntax),ast_builder::form("number","1")});
    });
    pp.on_extension("ns::zero",[](ast_builder& b,const ppx_invocation& x) {
        assert(!x.payload);
        return b.make("number","0");
    });
    pp.install(c.get());
    assert(sh_set_semantic_analysis(c.get(),1));
    ok(c.get(),"int f(int x) { unless (x+1) return [%twice(x*2)]; return [%incr(x)]+[%ns::zero()]; }");
    shiba30::translation t(c.get());
    assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED);
    assert(t.find("unless").empty());
    assert(t.find("if").size()==1);
    assert(t.find(ppx_node_kind).empty());
    assert(t.find(ppx_node_kind,SH_CST).size()==3);
    bad(c.get(),"int f(void) { return [%unknown(1)]; }","unknown PPX extension");
    bool reported=false;
    for (std::size_t i=0;i<sh_diag_count(c.get());++i) {
        sh_diag_record r{};
        assert(sh_diag_at(c.get(),i,&r));
        if (std::string_view(r.code)=="SHIBA.PPX.EXPANSION") {
            assert(r.logical_line==1 && r.logical_file);
            reported=true;
        }
    }
    assert(reported);
    bad(c.get(),"int f(void) { return [%twice()]; }","twice requires expression");
    ok(c.get(),"int f(void) { return [%twice(1)]; }"); // context reusable
}
void attribute_and_rewrite() {
    ppx_registry pp;
    auto c=make_context();
    pp.on_attribute(attributes::syntax::standard,"shiba::replace_body",
        [](ast_builder& b,const attributes::attribute& a,const node& n) {
            assert(a.arguments && *a.arguments=="7");
            auto result=n;
            for (auto& child:result.children) {
                if (b.capture(child).kind=="compound") {
                    auto value=b.add("number","7");
                    auto ret=b.add("return","",{value});
                    child=b.add("compound","",{ret});
                }
            }
            return result;
        });
    rewrite::Rewriter simplifier;
    simplifier.add_rule(rewrite::Rule("add-zero",
        rewrite::Term(ast_builder::term_key("binary","+"),{rewrite::Term("?x"),
            rewrite::Term(ast_builder::term_key("number","0"))}),rewrite::Term("?x")));
    pp.on_rewrite("binary",std::move(simplifier));
    pp.install(c.get(),SH_TRANSFORM);
    ok(c.get(),"[[shiba::replace_body(7)]] int f(void) { return 1; } int g(int x) { return x+0; }");
    shiba30::translation t(c.get());
    assert(t.find("binary").empty());
    bool seven=false;
    for (auto id:t.find("number")) seven |= t.get(id).text=="7";
    assert(seven);
    // Fresh names preserve scope identity while avoiding existing text.
    auto e=t.find("function").front();
    ast_builder b(t,e);
    auto a=b.scoped_name(123,"x"), a2=b.scoped_name(123,"x");
    assert(a==a2 && a!=b.scoped_name(124,"x"));
    assert(b.fresh("x")!=b.fresh("x"));
    b.add("identifier","shiba_generated_999_later");
    assert(b.scoped_name(999,"later")=="shiba_generated_999_later_1");
}
void derived_profile() {
    auto r=core_registry();
    service syntax{"ppx.demo.syntax", role::parser, {}, [](sh_context* c) {
        return sh_register(c, SH_LANGUAGE, "ppx-demo",
            [](sh_context* c, const sh_request* req, void*) -> int {
                // A custom language's parser emits its own grammar vocabulary.
                sh_node root{"demo.shorthand", "", 0, req->size, nullptr, 0};
                sh_id id=sh_add(c,SH_AST,&root);
                return id!=SH_NONE && sh_set_root(c,SH_AST,id);
            }, nullptr) && sh_set_language(c,"ppx-demo");
    }};
    r.add_service(std::move(syntax));
    r.add_service({"ppx.demo.model",role::semantic,{"ppx.demo.syntax"},[](sh_context* c) {
        return sh_semantic_register(c,"ppx-demo",[](sh_context* c,void*) -> sh_semantic_state {
            sh_node n{};
            return sh_get(c,SH_AST,sh_root(c,SH_AST),&n) &&
                   std::string_view(n.kind)=="demo.expanded" ? SH_SEMANTIC_CHECKED : SH_SEMANTIC_INVALID;
        },nullptr) && sh_semantic_select(c,"ppx-demo");
    }});
    service extension{"ppx.demo.expand",role::ppx,{"ppx.demo.syntax"},{}};
    extension.install_scoped=[](sh_context* c,lifetime& owner) {
        auto* pp=owner.make<ppx_registry>();
        pp->on_node("demo.shorthand",[](ast_builder& b,sh_id,const shiba30::node&) {
            return b.make("demo.expanded","typed");
        });
        pp->install(c);
        return 1;
    };
    r.add_service(std::move(extension));
    profile p;
    p.name="PPX-demo"; p.base="ShibaCore"; p.semantic_default=true;
    p.services={{role::parser,"ppx.demo.syntax"},{role::semantic,"ppx.demo.model"},
                {role::ppx,"ppx.demo.expand"}};
    r.add_profile(std::move(p));
    auto result=r.compile("PPX-demo","shorthand","demo.lang");
    if (!result) { std::cerr<<result.error()<<'\n'; std::abort(); }
    assert(result.semantic_status()==SH_SEMANTIC_CHECKED);
    assert(result.tree().find("demo.expanded").size()==1);
    assert(r.compile("PPX-demo","shorthand","demo.lang")); // fresh scoped registry
}
void introduced_meta_names() {
    ppx_registry pp;
    auto c=make_context();
    register_ppx_envelope(c.get());
    pp.on_meta("introduce",[](meta::Syntax,meta::ExpansionContext& context) {
        auto fresh = meta::Syntax::identifier("temporary",context.fresh_scope());
        return ast_builder::form("binary","+",{
            ast_builder::introduced_identifier("identifier",fresh),
            ast_builder::introduced_identifier("identifier",fresh)});
    });
    pp.install(c.get(),SH_TRANSFORM);
    ok(c.get(),"int f(void) { return [%introduce()]+[%introduce()]; }");
    shiba30::translation t(c.get());
    std::map<std::string,std::size_t> names;
    t.walk([&](auto,const auto& n,auto) {
        if(n.kind=="identifier"&&n.text.starts_with("shiba_generated_")) ++names[n.text];
    });
    assert(names.size()==2);
    for(auto& [name,count]:names) { assert(name.ends_with("temporary") && count==2); }
}
void invalid_rewrite() {
    ppx_registry pp({2,4,10000,128,100000});
    auto c=make_context();
    register_ppx_envelope(c.get());
    pp.on_extension("share",[](ast_builder& b,const ppx_invocation& x){
        return b.make("binary","+",{*x.payload,*x.payload}); // sharing is invalid
    });
    pp.install(c.get(),SH_TRANSFORM);
    bad(c.get(),"int f(void){ return [%share(1)]; }","walk failed");
}
}

int main() {
    compositional_ast();
    rollback_and_limits();
    desugar_and_meta();
    attribute_and_rewrite();
    invalid_rewrite();
    introduced_meta_names();
    derived_profile();
}
