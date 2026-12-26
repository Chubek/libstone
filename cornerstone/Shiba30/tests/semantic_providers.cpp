#include <shiba30/semantic.hpp>
#include <shiba30/diagnostic_engine.hpp>
#include <iostream>
#include <stdexcept>
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::string("provider check: ")+#x);}while(0)
using namespace shiba30;
int main() {
    try {
        session s;
        size_t calls=0;
        s.register_semantic_model("demo",[&](translation t){
            ++calls;
            for(auto id:t.find("number")){
                sh_semantic_type type{"long",0,0,0,0,0};
                CHECK(sh_semantic_publish_type(t.native(),id,&type));
            }
            return SH_SEMANTIC_CHECKED;
        }).set_semantic_model("demo");
        auto t=s.parse("int f(void){return 1;}");
        auto n=t.find("number").at(0);
        auto revision=sh_semantic_revision(t.native());
        semantic_model m(t);
        CHECK(m.status()==SH_SEMANTIC_CHECKED&&m.type_of(n).base==scalar_kind::long_&&calls==1);
        t.rewrite(n,"number","2");
        CHECK(sh_semantic_status(t.native())==SH_SEMANTIC_STALE&&sh_semantic_revision(t.native())!=revision);
        sh_semantic_type raw{};CHECK(!sh_semantic_type_at(t.native(),n,&raw));
        CHECK(sh_semantic_analyze(t.native()));
        CHECK(calls==2&&sh_semantic_type_at(t.native(),n,&raw));
        CHECK(m.syntax().get(n).text=="1"); // old owned snapshot
        s.register_semantic_rule("no-two",[](translation t){
            for(auto id:t.find("number")) if(t.get(id).text=="2"){
                CHECK(sh_semantic_emit(t.native(),id,"shiba.semantic.no-two","two is forbidden",0));
                return SH_SEMANTIC_INVALID;
            }
            return SH_SEMANTIC_CHECKED;
        });
        CHECK(!sh_semantic_analyze(t.native())&&sh_semantic_status(t.native())==SH_SEMANTIC_INVALID);
        CHECK(sh_diag_has_errors(t.native()));s.remove_semantic_rule("no-two");
        CHECK(sh_semantic_analyze(t.native()));
        CHECK(!sh_diag_has_errors(t.native()));

        session invalid;
        invalid.semantics().on(SH_TRANSFORM,[](translation t){
            for(auto id:t.find("number"))t.rewrite(id,"identifier","undeclared_after_transform");
        });
        bool rejected=false;try{invalid.compile("int f(void){return 42;}", "demo.c");}catch(const error&){rejected=true;}
        CHECK(rejected&&sh_diag_has_errors(invalid.native()));
        diagnostic_engine diags(invalid.native());
        CHECK(diags.size()>=1);
        bool unresolved=false;for(auto&r:diags.records())if(r.code=="shiba.semantic.unresolved")unresolved=true;
        CHECK(unresolved);

        session incomplete;
        incomplete.register_semantic_model("unknown",[](translation){return SH_SEMANTIC_INCOMPLETE;})
                  .set_semantic_model("unknown");
        incomplete.parse("int x;");
        CHECK(sh_semantic_status(incomplete.native())==SH_SEMANTIC_INCOMPLETE);

        session phases;
        phases.semantics().semantic_stage(SH_SEMANTIC_CONSTANTS,[](translation){
            return SH_SEMANTIC_INCOMPLETE; // explicitly declined by an alternate service
        });
        phases.parse("static_assert(0);");
        CHECK(sh_semantic_status(phases.native())==SH_SEMANTIC_INCOMPLETE);
        phases.semantic_stage(SH_SEMANTIC_CONSTANTS);
        CHECK(!sh_semantic_analyze(phases.native()));

        session native; native.semantics();
        auto nt=native.parse("typedef int T; T f(T x){ T y=x; return y; }");
        semantic_model nm(nt);
        CHECK(nm.status()==SH_SEMANTIC_CHECKED&&nm.diagnostics().empty());
        auto ref=nt.find("identifier").back();
        CHECK(nm.type_of(ref).integral()&&nm.symbols().declaration_of(ref)!=SH_NONE);

        // The target profile fixes widths, not the implementation-defined
        // result of converting an out-of-range integer to a signed type.
        session conversions;
        conversions.semantics();
        sh_semantic_target target{8,16,32,64,64,64,1};
        CHECK(sh_semantic_set_target(conversions.native(), &target));
        conversions.parse("static_assert((signed char)255 == -1);");
        CHECK(sh_semantic_status(conversions.native())==SH_SEMANTIC_INCOMPLETE);
        std::cout<<"Semantic providers, shared facts and invalidation passed\n";
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
