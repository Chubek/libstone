#include "Rewriting.hpp"
#include <iostream>
namespace fp=Firestone::proof;
namespace rw=henpeck::algorithms::rewriting;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    fp::Theory theory;auto ty=fp::Type::integer();
    auto f=fp::Term::free("f",fp::Type::arrow(ty,ty));
    auto g=fp::Term::free("g",fp::Type::arrow(ty,ty));
    auto h=fp::Term::free("h",fp::Type::arrow(ty,ty));
    auto a=fp::Term::free("a",ty),x=fp::Term::bound(0,ty);
    auto F=[&](fp::Term z){return fp::apply(f,z);};
    auto G=[&](fp::Term z){return fp::apply(g,z);};
    auto H=[&](fp::Term z){return fp::apply(h,z);};
    auto schema=[&](fp::Term l,fp::Term r){return fp::Term::bind(fp::Op::Forall,ty,fp::equal(l,r));};
    auto eq=schema(F(F(x)),F(x));fp::Context ctx{eq};fp::Budget budget;
    auto rule=rw::Rule::assumption(theory,eq,ctx,budget);CHECK(rule);
    rw::Rewriter rewriter(theory,ctx);rewriter.add(*rule);
    auto result=rewriter.normalize(F(F(F(a))));
    CHECK(result.term==F(a)&&result.steps==2&&fp::Kernel().check(theory,result.proof));
    CHECK(result.proof.claim.assumptions==ctx);
    auto unrelated=fp::Judgment{ctx,fp::equal(F(a),G(a))};
    CHECK(!rw::tactic()(theory,unrelated,{},{}));
    auto goal=fp::Judgment{ctx,fp::equal(F(F(a)),F(a))};
    auto proof=rw::tactic()(theory,goal,{},{});CHECK(proof&&fp::Kernel().check(theory,*proof));
    // Nonlinear schema matching must respect repeated variables, and reject
    // equations whose RHS grows the count of a parameter.
    auto add=[](fp::Term p,fp::Term q){return fp::binary(fp::Op::Add,p,q);};
    auto repeated=schema(add(x,x),x);
    fp::Context nonlinear{repeated};rw::Rewriter non(theory,nonlinear);
    auto n=rw::Rule::assumption(theory,repeated,nonlinear,budget);CHECK(n);non.add(*n);
    CHECK(non.normalize(add(a,a)).term==a);
    CHECK(non.normalize(add(a,F(a))).term==add(a,F(a)));
    auto equal_size=schema(F(x),G(x));fp::Context orientable{equal_size};
    auto orient=rw::Rule::assumption(theory,equal_size,orientable,budget);CHECK(orient);
    rw::Rewriter ordered(theory,orientable);ordered.add(*orient);
    CHECK(ordered.normalize(F(a)).term==ordered.normalize(G(a)).term);
    auto y=fp::Term::bound(1,ty);
    auto commute=fp::Term::bind(fp::Op::Forall,ty,schema(add(x,y),add(y,x)));
    fp::Context ambiguous{commute};
    CHECK(!rw::Rule::assumption(theory,commute,ambiguous,budget));
    // Critical pair at F(G(H(x))): outer -> G(H(x)), inner -> x;
    // completion learns G(H(x)) -> x via independently checked replay.
    auto e1=schema(F(G(H(x))),G(H(x))),e2=schema(F(G(H(x))),x);
    fp::Context completion_context{e1,e2};
    std::vector<fp::Certificate> equations;
    for(const auto& e:completion_context)equations.push_back(fp::certificate(theory,{{fp::Rule::Assume,{}, {e}}},0,{{e},e}));
    auto completed=rw::Completion(theory,completion_context).run(equations);
    CHECK(completed.status==rw::CompletionResult::Status::Saturated&&completed.rules.size()>=3);
    rw::Rewriter completed_rewriter(theory,completion_context);
    for(const auto& r:completed.rules){
        CHECK(fp::Kernel().check(theory,r.evidence()));completed_rewriter.add(r);
    }
    CHECK(completed_rewriter.normalize(G(H(a))).term==a);
    // Genuine nested overlap at the argument of F, not a root collision.
    auto outer=schema(F(G(H(x))),H(x)),inner=schema(G(H(x)),x);
    fp::Context nested_context{outer,inner};std::vector<fp::Certificate> nested_eqs;
    for(const auto& e:nested_context)nested_eqs.push_back(fp::certificate(theory,{{fp::Rule::Assume,{}, {e}}},0,{{e},e}));
    auto nested=rw::Completion(theory,nested_context).run(nested_eqs);
    CHECK(nested.status==rw::CompletionResult::Status::Saturated&&nested.rules.size()>=3);
    rw::Rewriter nested_rewriter(theory,nested_context);
    for(const auto& r:nested.rules)nested_rewriter.add(r);
    CHECK(nested_rewriter.normalize(F(a)).term==nested_rewriter.normalize(H(a)).term);
    // Occurs-check in the overlap unifier.
    auto meta=fp::Term::free("meta",ty);rw::Subst substitution;
    CHECK(!rw::unify(meta,F(meta),{meta},substitution,budget));
    auto bad=equations.front();bad.claim.conclusion=schema(F(x),x);
    bool rejected=false;try{rw::Rule::orient(theory,bad,completion_context,budget);}catch(const fp::Error&){rejected=true;}CHECK(rejected);
    auto limited=rw::Completion(theory,completion_context,{}, {},{1,2,1}).run(equations);
    CHECK(limited.status==rw::CompletionResult::Status::ResourceLimit);
    auto reflexive=schema(F(x),F(x));
    auto assume=[&](const fp::Term& e){return fp::certificate(theory,{{fp::Rule::Assume,{}, {e}}},0,{{e},e});};
    auto trivial=rw::Completion(theory,{reflexive}).run({assume(reflexive)});
    CHECK(trivial.status==rw::CompletionResult::Status::Saturated&&trivial.rules.empty()&&trivial.unresolved.empty());
    // A nonorientable fork encountered before another pair adds a rule must
    // still be available as checked evidence when the pass limit is reached.
    auto fork_root=H(add(x,y));
    auto fork1=fp::Term::bind(fp::Op::Forall,ty,schema(fork_root,add(x,y)));
    auto fork2=fp::Term::bind(fp::Op::Forall,ty,schema(fork_root,add(y,x)));
    fp::Context forks{fork1,fork2,e1,e2};
    auto partial=rw::Completion(theory,forks,{}, {},{1,64,1024}).run({assume(fork1),assume(fork2),assume(e1),assume(e2)});
    CHECK(partial.status==rw::CompletionResult::Status::Incomplete&&partial.rules.size()==5);
    CHECK(!partial.unresolved.empty());
    for(const auto& pending:partial.unresolved)
        CHECK(pending.claim.assumptions==forks&&fp::Kernel().check(theory,pending));
    std::cout<<"checked quantified matching, contextual rewriting and critical-pair completion passed\n";
}
