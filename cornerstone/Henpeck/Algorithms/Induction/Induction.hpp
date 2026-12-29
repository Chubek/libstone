#pragma once
#include <libproof/LibProof.hpp>
#include "../../Inductives/Inductive.hpp"

namespace henpeck::algorithms::induction {
namespace p=Firestone::proof;
namespace dt=p::dtt;
namespace ind=Henpeck::inductive;

// Plan the two obligations for an existing universally quantified Nat goal.
// The eigenvariable is fresh in the complete input judgment. Plans carry
// no theorem authority: assemble_natural reconstructs and checks them.
struct NaturalPlan {
    p::Term motive,variable;
    p::Judgment base,step;
};
inline NaturalPlan natural_plan(const p::Theory& t,const p::Judgment& goal,p::Limits limits={}){
    p::Budget b(limits);t.validate(goal,b);
    auto q=goal.conclusion;
    p::require(q.op()==p::Op::Forall&&q.binder_type()==p::Type::natural(),"expected universal Nat goal");
    auto motive=p::Term::bind(p::Op::Lambda,p::Type::natural(),q.args()[0]);
    auto v=p::fresh_variable(goal,p::Type::natural(),b);
    auto base=p::instantiate(motive,p::natural(0),b);
    auto premise=p::instantiate(motive,v,b);
    auto next=p::instantiate(motive,p::unary(p::Op::Succ,v),b);
    auto step=p::abstract(p::Op::Forall,v,p::implies(premise,next),b);
    return {motive,v,{goal.assumptions,base},{goal.assumptions,step}};
}
inline p::Certificate assemble_natural(const p::Theory& t,const p::Judgment& goal,
                                       const p::Certificate& base,const p::Certificate& step,
                                       p::Policy policy={},p::Limits limits={}){
    auto plan=natural_plan(t,goal,limits);
    p::require(base.claim==plan.base&&step.claim==plan.step,"natural induction obligation mismatch");
    auto result=p::induction(t,plan.motive,plan.variable,base,step,policy,limits);
    p::require(result.claim==goal&&bool(p::Kernel().check(t,result,policy,limits)),"induction goal replay failed");
    return result;
}
inline p::Tactic natural(p::Tactic base_solver=p::auto_tactic(),p::Tactic step_solver=p::auto_tactic()){
    return [base_solver=std::move(base_solver),step_solver=std::move(step_solver)]
        (const p::Theory& t,const p::Judgment& goal,const p::Policy& policy,p::Limits limits)->std::optional<p::Certificate>{
        if(goal.conclusion.op()!=p::Op::Forall||goal.conclusion.binder_type()!=p::Type::natural())return {};
        auto plan=natural_plan(t,goal,limits);
        auto local=limits;local.steps/=2;
        auto base=p::run_tactic(base_solver,t,plan.base,policy,local);
        if(!base)return {};
        auto step=p::run_tactic(step_solver,t,plan.step,policy,local);
        if(!step)return {};
        return assemble_natural(t,goal,*base,*step,policy,limits);
    };
}

// The motive/method elaboration is separate from the trusted FHI1 kernel.
// These types are derived from the admitted signature, including index
// references to preceding Nat fields and one IH per direct recursive field.
struct StructuralPlan {
    std::vector<dt::Expr> motive_types;
    std::vector<dt::Expr> method_types;
};
inline dt::Expr motive_type(const ind::Signature& sig,std::size_t fid,dt::Level level){
    auto n=sig.families().at(fid).index_count;
    std::vector<dt::Expr> indices;
    for(std::size_t i=0;i<n;++i)indices.push_back(dt::var(n-i-1));
    auto result=dt::pi(ind::family(fid,indices),dt::universe(level));
    for(std::size_t i=0;i<n;++i)result=dt::pi(dt::nat(),result);
    return result;
}
inline dt::Expr method_type(const ind::Signature& sig,std::size_t cid,
                            const std::vector<dt::Expr>& motives,p::Budget& b){
    const auto& c=sig.constructors().at(cid);
    const auto n=c.fields.size();
    std::vector<dt::Expr> field_types,ih_types;
    for(const auto& f:c.fields){
        b.tick();field_types.push_back(f.ordinary?*f.ordinary:ind::family(f.recursive_family,f.indices));
    }
    for(std::size_t i=0;i<n;++i){
        b.tick();
        const auto& f=c.fields[i];if(f.ordinary)continue;
        auto depth=n+ih_types.size();
        std::vector<dt::Expr> prior;
        for(std::size_t j=0;j<i;++j)prior.push_back(dt::var(depth-j-1));
        auto is=ind::substitute_indices(f.indices,prior,b);
        auto motive=dt::lift(motives.at(f.recursive_family),static_cast<std::ptrdiff_t>(depth),0,b);
        ih_types.push_back(dt::app(ind::apply_all(motive,is),dt::var(depth-i-1)));
    }
    auto depth=n+ih_types.size();
    std::vector<dt::Expr> args;
    for(std::size_t i=0;i<n;++i)args.push_back(dt::var(depth-i-1));
    auto is=ind::substitute_indices(c.result_indices,args,b);
    auto motive=dt::lift(motives.at(c.family),static_cast<std::ptrdiff_t>(depth),0,b);
    auto result=dt::app(ind::apply_all(motive,is),ind::construct(cid,args));
    for(auto i=ih_types.rbegin();i!=ih_types.rend();++i)result=dt::pi(*i,result);
    for(auto i=field_types.rbegin();i!=field_types.rend();++i)result=dt::pi(*i,result);
    return ind::normalize(sig,result,b);
}
inline StructuralPlan structural_plan(const ind::Signature& sig,const std::vector<dt::Expr>& motives,
                                       p::Limits limits={}){
    p::Budget b(limits);
    p::require(motives.size()==sig.families().size(),"one motive per family required");
    StructuralPlan out;
    ind::Checker check(sig);
    auto each=limits;each.steps/=motives.size()+1;
    for(std::size_t i=0;i<motives.size();++i){
        b.tick();
        auto type=ind::normalize(sig,check.infer_closed(motives[i],each),b);
        auto body=type;
        for(std::size_t k=0;k<=sig.families()[i].index_count;++k){
            p::require(body.kind()==dt::Kind::Pi,"induction motive arity");
            body=body.args()[1];
        }
        p::require(body.kind()==dt::Kind::Universe,"motive must return types");
        auto expected=motive_type(sig,i,body.index());
        p::require(ind::normalize(sig,expected,b)==type,"motive family type mismatch");
        out.motive_types.push_back(std::move(expected));
    }
    for(std::size_t i=0;i<sig.constructors().size();++i)out.method_types.push_back(method_type(sig,i,motives,b));
    return out;
}
// Build a reusable dependent eliminator function with one binder per index,
// followed by the scrutinee binder. A single kernel check checks every
// provided constructor method against its exact branch obligation.
inline ind::Result structural(const ind::Signature& sig,std::size_t fid,
                              const std::vector<dt::Expr>& motives,
                              const std::vector<dt::Expr>& methods,p::Limits limits={}){
    try{
        p::Budget b(limits);
        auto plan=structural_plan(sig,motives,limits);
        p::require(fid<sig.families().size()&&methods.size()==plan.method_types.size(),"structural induction arity");
        const auto n=sig.families()[fid].index_count;
        std::vector<dt::Expr> indices,lifted_motives,lifted_methods,target_indices;
        for(std::size_t i=0;i<n;++i){
            indices.push_back(dt::var(n-i-1));target_indices.push_back(dt::var(n-i));
        }
        auto domain=ind::family(fid,indices);
        for(const auto& m:motives)lifted_motives.push_back(dt::lift(m,static_cast<std::ptrdiff_t>(n+1),0,b));
        for(const auto& m:methods)lifted_methods.push_back(dt::lift(m,static_cast<std::ptrdiff_t>(n+1),0,b));
        auto body=ind::eliminate(fid,lifted_motives,lifted_methods,dt::var(0));
        auto target=dt::app(ind::apply_all(lifted_motives[fid],target_indices),dt::var(0));
        auto term=dt::lam(domain,body),type=dt::pi(domain,target);
        for(std::size_t i=0;i<n;++i){term=dt::lam(dt::nat(),term);type=dt::pi(dt::nat(),type);}
        return ind::Checker(sig).check_with_budget(term,type,b);
    }catch(const p::Error& e){return {{},{e.status(),e.what(),{}}};}
    catch(const std::bad_alloc&){return {{},{p::Status::ResourceLimit,"allocation failure",{}}};}
    catch(const std::exception& e){return {{},{p::Status::Error,e.what(),{}}};}
}

// A symbolic ranking certificate proves an integer-valued measure is in
// Nat and strictly decreases on a declared (guarded) recursive transition.
// A tuple uses strict lexicographic order, which is well founded on finite
// products of Nat. The caller must establish that these transition schemas
// cover every recursive call. Nothing here admits a general recursive term.
struct MeasureTransition {
    p::Context guard;
    std::vector<p::Term> before,after;
};
inline p::Judgment measure_goal(const p::Theory& t,const MeasureTransition& edge,p::Limits limits={}){
    p::Budget b(limits);
    p::require(!edge.before.empty()&&edge.before.size()==edge.after.size(),"ranking tuple arity");
    p::bounded(edge.before.size()<=16,"ranking tuple limit");
    auto zero=p::integer(0);
    auto nonnegative=p::Term::truth(true);
    auto lex=p::Term::truth(false);
    for(std::size_t k=edge.before.size();k>0;--k){
        auto i=k-1;
        b.tick();auto a=edge.before[i],c=edge.after[i];
        p::require(a.type()==p::Type::integer()&&c.type()==p::Type::integer(),"ranking coordinates must be mathematical Int");
        nonnegative=p::conjunction(p::binary(p::Op::Le,zero,a),p::conjunction(p::binary(p::Op::Le,zero,c),nonnegative));
        lex=p::disjunction(p::binary(p::Op::Lt,c,a),p::conjunction(p::equal(a,c),lex));
    }
    p::Judgment goal{edge.guard,p::conjunction(nonnegative,lex)};
    t.validate(goal,b);return goal;
}
inline bool verify_measure(const p::Theory& t,const MeasureTransition& edge,
                           const p::Certificate& cert,const p::Policy& policy={},p::Limits limits={}){
    try{
        return cert.claim==measure_goal(t,edge,limits)&&bool(p::Kernel().check(t,cert,policy,limits));
    }catch(const p::Error&){return false;}
}
inline std::optional<p::Certificate> certify_measure(const p::Theory& t,const MeasureTransition& edge,
                                      const p::Tactic& solver,const p::Policy& policy={},p::Limits limits={}){
    auto result=p::run_tactic(solver,t,measure_goal(t,edge,limits),policy,limits);
    if(!result||!verify_measure(t,edge,*result,policy,limits))return {};
    return result;
}

// Explicit finite well-founded relation. State identities are natural
// indices 0..n-1, and rank validation proves that every declared predecessor
// has a strictly smaller natural measure. No claim is made about omitted
// edges of an external relation; the caller must supply the entire relation.
struct RankedNode { std::uint64_t rank; std::vector<std::size_t> predecessors; };
using RankedRelation=std::vector<RankedNode>;
inline std::vector<std::size_t> rank_order(const RankedRelation& relation,p::Budget& b){
    p::bounded(relation.size()<=b.limits().nodes,"ranked state limit");
    std::vector<std::pair<std::uint64_t,std::size_t>> sorted;
    for(std::size_t i=0;i<relation.size();++i){
        b.tick();std::set<std::size_t> seen;
        for(auto j:relation[i].predecessors){
            b.tick();
            p::require(j<relation.size()&&seen.insert(j).second,"invalid or duplicate predecessor");
            p::require(relation[j].rank<relation[i].rank,"nondecreasing recursive/induction edge");
        }
        sorted.emplace_back(relation[i].rank,i);
    }
    std::sort(sorted.begin(),sorted.end(),[&](const auto& a,const auto& c){
        b.tick();return a<c;
    });
    std::vector<std::size_t> out;
    for(auto x:sorted)out.push_back(x.second);
    return out;
}
struct RankedPlan {
    std::vector<std::size_t> order;
    std::vector<p::Judgment> obligations;
};
namespace detail {
inline RankedPlan ranked_plan(const p::Theory& t,const RankedRelation& relation,
                              const p::Term& motive,const p::Context& assumptions,p::Budget& b){
    const auto& limits=b.limits();
    p::require(motive.op()==p::Op::Lambda&&motive.binder_type()==p::Type::natural()&&motive.args()[0].type()==p::Type::boolean(),"ranked induction motive must be Nat -> Bool lambda");
    p::require(!motive.contains_local(),"elaborator local in ranked motive");
    t.validate(motive,b);
    p::bounded(assumptions.size()<=limits.nodes,"ranked assumption limit");
    for(const auto& assumption:assumptions){
        p::require(!assumption.contains_local(),"elaborator local in ranked assumptions");
        t.proposition(assumption,b);
    }
    if(relation.empty())t.proposition(p::Term::truth(true),b);
    auto order=rank_order(relation,b);
    std::vector<p::Term> properties;
    std::size_t retained=0;
    for(std::size_t i=0;i<relation.size();++i){
        auto prop=p::instantiate(motive,p::natural(i),b);
        t.proposition(prop,b);
        p::bounded(prop.key().size()<=limits.bytes-retained,"ranked property bytes");retained+=prop.key().size();
        properties.push_back(std::move(prop));
    }
    std::vector<p::Judgment> goals;
    for(std::size_t i=0;i<relation.size();++i){
        const auto capacity=std::min(limits.nodes,(limits.bytes-retained)/sizeof(p::Term));
        p::bounded(assumptions.size()<=capacity,"ranked context limit");
        b.tick(assumptions.size()+1);
        p::Context ctx=assumptions;
        for(auto j:relation[i].predecessors){
            b.tick();
            if(ctx.count(properties[j]))continue;
            p::bounded(ctx.size()<capacity,"ranked context limit");
            ctx.insert(properties[j]);
        }
        retained+=ctx.size()*sizeof(p::Term);
        goals.push_back({std::move(ctx),properties[i]});
    }
    return {std::move(order),std::move(goals)};
}
} // namespace detail

inline RankedPlan well_founded_plan(const p::Theory& t,const RankedRelation& relation,
                                    const p::Term& motive,const p::Context& assumptions={},
                                    p::Limits limits={}){
    p::Budget b(limits);
    return detail::ranked_plan(t,relation,motive,assumptions,b);
}
// Replay the local induction hypotheses and discharge each predecessor using
// already-derived proofs. The final theorem is the balanced conjunction of
// the property at all graph states under the original assumptions.
inline p::Certificate well_founded(const p::Theory& t,const RankedRelation& relation,
                                    const p::Term& motive,const p::Context& assumptions,
                                    const std::vector<p::Certificate>& branches,
                                    p::Policy policy={},p::Limits limits={}){
    p::require(branches.size()==relation.size(),"ranked induction branch count");
    p::Budget b(limits);
    auto plan=detail::ranked_plan(t,relation,motive,assumptions,b);
    auto replay=[&](const p::Certificate& cert,const std::string& location){
        auto remaining=limits;
        remaining.steps-=b.used();
        auto checked=p::Kernel().check(t,cert,policy,remaining);
        b.tick(checked.steps);
        if(!checked)throw p::Error(location+": "+checked.diagnostic.message,checked.diagnostic.status);
    };
    std::vector<p::ProofNode> nodes;
    auto add=[&](p::ProofNode n){b.tick();p::bounded(nodes.size()<limits.nodes,"ranked proof node limit");nodes.push_back(std::move(n));return nodes.size()-1;};
    std::vector<p::ProofId> roots(relation.size());
    for(auto i:plan.order){
        const auto& cert=branches[i];const auto& goal=plan.obligations[i];
        p::require(cert.claim==goal,"ranked induction branch judgment mismatch");
        p::bounded(cert.nodes.size()<=limits.nodes-nodes.size(),"ranked proof node limit");
        replay(cert,"ranked induction branch "+std::to_string(i));
        auto offset=nodes.size();
        for(const auto& original:cert.nodes){
            b.tick(original.premises.size());
            auto n=original;
            for(auto& x:n.premises)x+=offset;
            add(std::move(n));
        }
        auto root=offset+cert.root;
        std::map<p::Term,std::size_t> discharge;
        for(auto j:relation[i].predecessors){
            b.tick();
            auto prop=plan.obligations[j].conclusion;
            if(!assumptions.count(prop))discharge.emplace(std::move(prop),j);
        }
        for(const auto& [property,predecessor]:discharge){
            // The predecessor's proof is already under the common assumptions.
            // Applying it immediately cannot reintroduce a discharged hypothesis.
            root=add({p::Rule::ImpIntro,{root},{property}});
            root=add({p::Rule::ImpElim,{root,roots[predecessor]}});
        }
        roots[i]=root;
    }
    auto fold=[&](auto&& self,std::size_t begin,std::size_t end)->std::pair<p::ProofId,p::Term>{
        if(begin==end)return {add({p::Rule::Truth}),p::Term::truth(true)};
        if(end-begin==1)return {roots[begin],plan.obligations[begin].conclusion};
        auto mid=begin+(end-begin)/2;
        auto a=self(self,begin,mid),c=self(self,mid,end);
        return {add({p::Rule::AndIntro,{a.first,c.first}}),p::conjunction(a.second,c.second)};
    };
    auto result=fold(fold,0,relation.size());
    auto root=add({p::Rule::Weaken,{result.first},std::vector<p::Term>(assumptions.begin(),assumptions.end())});
    // Every branch is independently live and every branch root feeds the fold.
    auto cert=p::certificate(t,std::move(nodes),root,{assumptions,std::move(result.second)},limits);
    replay(cert,"ranked induction final replay");
    return cert;
}
// Constructive recursion over precisely the finite, rank-checked dependency
// relation. The callback sees only previously computed predecessor values.
// This guarantees the dependency schedule is terminating, not that an
// arbitrary host callback is itself total or logically correct.
template<class Value,class Method>
std::vector<Value> ranked_fold(const RankedRelation& relation,Method method,p::Limits limits={}){
    p::Budget b(limits);
    auto order=rank_order(relation,b);
    std::vector<std::optional<Value>> values(relation.size());
    for(auto i:order){
        b.tick();std::vector<Value> prior;
        for(auto j:relation[i].predecessors){b.tick();prior.push_back(*values[j]);}
        values[i]=method(i,prior);
    }
    std::vector<Value> out;
    for(auto& v:values)out.push_back(std::move(*v));
    return out;
}
}
