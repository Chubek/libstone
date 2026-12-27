#include "shiba30/scheme.hpp"
#include <cassert>
#include <cstring>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>

using namespace std::literals;
using Context = std::unique_ptr<sh_context,decltype(&sh_free)>;
static Context context() {
    Context c(sh_new(),sh_free);
    assert(c && shiba30::frontend::install_scheme(c.get()));
    return c;
}
static bool compile(sh_context* c,std::string_view s,const char* target="ast") {
    sh_options o{};
    o.target=target;
    o.format="json";
    o.sink="memory";
    o.no_preprocess=1;
    o.no_scripts=1;
    return sh_compile(c,s.data(),s.size(),"test.scm",&o);
}
static sh_node node(sh_context* c,sh_tree t,sh_id id) {
    sh_node n{};
    assert(sh_get(c,t,id,&n));
    return n;
}
static sh_id find(sh_context* c,std::string_view kind,std::string_view text,size_t begin) {
    for(sh_id i=0;i<sh_count(c,SH_AST);++i) {
        auto n=node(c,SH_AST,i);
        if(n.kind==kind && n.text==text && n.begin==begin)return i;
    }
    return SH_NONE;
}
static size_t diagnostic(sh_context* c,std::string_view code,sh_diag_severity sev) {
    for(size_t i=0;i<sh_diag_count(c);++i) {
        sh_diag_record r{};
        assert(sh_diag_at(c,i,&r));
        if(r.code==code && r.severity==sev) return i;
    }
    return size_t(-1);
}
static void reconstruct(sh_context* c,sh_id id,std::string_view source,std::set<sh_id>& seen,std::string& out) {
    auto n=node(c,SH_CST,id);
    assert(seen.insert(id).second);
    assert(n.begin<=n.end && n.end<=source.size());
    if(n.count==0) {
        assert(n.begin==out.size());
        out+=source.substr(n.begin,n.end-n.begin);
    }
    for(size_t i=0;i<n.count;++i)reconstruct(c,n.children[i],source,seen,out);
}
int main() {
    auto c=context();
    const std::string source="; Scheme, not C\n#| outer #| inner |# comment |#\n(define x 40)\n(define (foo a . xs) (+ a x))\n(let ((x 2) (y x)) (+ x y))\n(let* ((x 1) (y x) (x 3)) (+ x y))\n(let loop ((n 3)) (if (= n 0) 0 (loop (- n 1))))\n(define (internal a) (define (self n) (if (= n 0) a (self (- n 1)))) (self a))\n(set! x 5)\n(quote (unknown . #(#t #\\space \"abc\")))\n";
    if(!compile(c.get(),source)) {
        std::cerr<<sh_error(c.get())<<'\n';
        return 1;
    }
    assert(sh_semantic_status(c.get())==SH_SEMANTIC_CHECKED);
    assert(node(c.get(),SH_AST,sh_root(c.get(),SH_AST)).kind=="scheme.program"sv);
    std::set<sh_id> seen;
    std::string reconstructed;
    reconstruct(c.get(),sh_root(c.get(),SH_CST),source,seen,reconstructed);
    assert(reconstructed==source);
    assert(seen.size()==sh_count(c.get(),SH_CST));
    const auto global_x=find(c.get(),"scheme.binding","x",source.find("x 40"));
    const auto let_x=find(c.get(),"scheme.binding","x",source.find("x 2"));
    const auto let_ref=find(c.get(),"scheme.identifier","x",source.find("y x))")+2);
    const auto let_body=find(c.get(),"scheme.identifier","x",source.find("(+ x y)")+3);
    const auto star_x=find(c.get(),"scheme.binding","x",source.find("x 1"));
    const auto star_ref=find(c.get(),"scheme.identifier","x",source.find("y x) (x 3")+2);
    assert(global_x!=SH_NONE && let_x!=SH_NONE && let_ref!=SH_NONE && let_body!=SH_NONE && star_x!=SH_NONE && star_ref!=SH_NONE);
    assert(sh_semantic_declaration(c.get(),let_ref)==global_x);
    assert(sh_semantic_declaration(c.get(),let_body)==let_x);
    assert(sh_semantic_declaration(c.get(),star_ref)==star_x);
    sh_semantic_type type{};
    const auto num=find(c.get(),"scheme.integer","40",source.find("40"));
    assert(num!=SH_NONE && sh_semantic_type_at(c.get(),num,&type) && type.spelling=="scheme.integer"sv);
    assert(compile(c.get(),source,"graph"));
    bool graph=false,binding=false;
    for(sh_id i=0;i<sh_instruction_count(c.get());++i) {
        sh_instruction n{};
        assert(sh_instruction_at(c.get(),i,&n));
        if(std::string_view(n.op).starts_with("scheme.frontend."))graph=true;
    }
    for(size_t i=0;i<sh_edge_count(c.get());++i) {
        sh_edge e{};
        assert(sh_edge_at(c.get(),i,&e));
        if(e.relation=="lexical-target"sv)binding=true;
    }
    assert(graph && binding);

    const std::string bad="(define value 1) valu";
    assert(!compile(c.get(),bad));
    auto idx=diagnostic(c.get(),"scheme.binding.unbound",SH_DIAG_ERROR);
    assert(idx!=size_t(-1));
    sh_diag_record record{};
    assert(sh_diag_at(c.get(),idx,&record));
    assert(record.has_span && bad.substr(record.begin,record.end-record.begin)=="valu");
    sh_repair_summary summary{};
    assert(sh_repair_generate(c.get(),idx,nullptr,&summary));
    bool repaired=false,valid=false;
    for(size_t i=0;i<sh_repair_count(c.get());++i) {
        size_t size=0;
        auto p=sh_repair_preview(c.get(),i,&size);
        if(p && std::string_view(p,size)=="(define value 1) value") {
            repaired=true;
            sh_repair_view view{};
            assert(sh_repair_get(c.get(),i,&view));
            for(size_t j=0;j<view.validation_count;++j) {
                sh_repair_evidence evidence{};
                assert(sh_repair_evidence_at(c.get(),i,j,&evidence));
                if(evidence.name=="custom:scheme.reference-syntax-binding"sv && evidence.verdict==SH_REPAIR_PASS)valid=true;
            }
        }
    }
    assert(repaired && valid);
    for(auto invalid: {"(define x 1","(lambda (x x) x)","(let ((x 1) (x 2)) x)","(quote a b)","(import (scheme base))","\x60(a b)","(if #t)","(set! + 1)"})
        assert(!compile(c.get(),invalid));
    assert(compile(c.get(),"(car)"));
    assert(diagnostic(c.get(),"scheme.call.arity",SH_DIAG_WARNING)!=size_t(-1));
    assert(compile(c.get(),"(define (f n) (cond ((= n 0) #t) (else (f (- n 1))))) (f 10)"));
    assert(sh_diag_count(c.get())==0);
    const std::string shadow="(let loop ((loop 1)) loop)";
    assert(compile(c.get(),shadow));
    const auto parameter=find(c.get(),"scheme.binding","loop",shadow.find("loop 1"));
    const auto reference=find(c.get(),"scheme.identifier","loop",shadow.rfind("loop"));
    assert(parameter!=SH_NONE && reference!=SH_NONE);
    assert(sh_semantic_declaration(c.get(),reference)==parameter);
    assert(!compile(c.get(),"(let loop ((x 1) (x 2)) x)"));
    std::cout<<"Scheme frontend tests passed\n";
}
