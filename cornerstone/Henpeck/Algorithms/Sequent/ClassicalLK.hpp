#pragma once
#include "Sequent.hpp"
#include "../../Solvers/SatProof.hpp"
namespace henpeck::algorithms::sequent::lk {
using fp::Term;using fp::Context;using fp::Op;
struct Sequent{
    Context left,right;
    friend bool operator==(const Sequent& a,const Sequent& b){return a.left==b.left&&a.right==b.right;}
    friend bool operator<(const Sequent& a,const Sequent& b){return std::tie(a.left,a.right)<std::tie(b.left,b.right);}
};
enum class Rule {Initial,BottomL,TopR,EqualityR,Weaken,Cut,AndL,AndR,OrL,OrR,ImpL,ImpR,NotL,NotR,ForallL,ForallR,ExistsL,ExistsR};
struct Node {Rule rule;Sequent sequent;std::vector<std::size_t> premises;std::optional<Term> principal,witness;};
struct Derivation {std::vector<Node> nodes;std::size_t root=0;};
inline Context refutation_context(const Sequent& s,fp::Budget& b){
    auto g=s.left;for(const auto& r:s.right){b.tick();g.insert(fp::negate(r));}return g;
}
inline Term disjunction(const Context& terms,fp::Budget& b){
    std::vector<Term> xs(terms.begin(),terms.end());
    auto fold=[&](auto&& self,std::size_t a,std::size_t z)->Term{
        b.tick();if(a==z)return Term::truth(false);if(z-a==1)return xs[a];
        auto m=a+(z-a)/2;return fp::disjunction(self(self,a,m),self(self,m,z));
    };
    return fold(fold,0,xs.size());
}
inline void validate(const fp::Theory& t,const Sequent& s,fp::Budget& b){
    fp::bounded(s.left.size()<=b.limits().nodes&&s.right.size()<=b.limits().nodes,"LK context size");
    for(const auto& p:s.left){b.tick();t.proposition(p,b);fp::require(!p.contains_local(),"unelaborated LK term");}
    for(const auto& p:s.right){b.tick();t.proposition(p,b);fp::require(!p.contains_local(),"unelaborated LK term");}
}
inline bool initial(const Sequent& s){for(const auto& a:s.left)if(s.right.count(a))return true;return false;}
// Shared exact rule-shape reconstruction. Contexts are sets, so exchange
// and contraction are implicit; weakening is explicit. Quantifier focus
// retains its principal for repeat instantiation.
inline std::vector<Sequent> premises(const fp::Theory& t,const Node& n,fp::Budget& b){
    validate(t,n.sequent,b);
    auto s=n.sequent;
    auto shape=[&](bool p,bool w){fp::require(bool(n.principal)==p&&bool(n.witness)==w,"LK rule payload");};
    if(n.principal){t.proposition(*n.principal,b);fp::require(!n.principal->contains_local(),"unelaborated LK principal");}
    if(n.witness){t.validate(*n.witness,b);fp::require(!n.witness->contains_local(),"unelaborated LK witness");}
    auto side=[&](bool left,Op op,bool keep=false){
        auto& ctx=left?s.left:s.right;
        fp::require(n.principal&&n.principal->op()==op&&ctx.count(*n.principal),"LK principal not on selected side");
        if(!keep)ctx.erase(*n.principal);
        return *n.principal;
    };
    using R=Rule;
    switch(n.rule){
    case R::Initial:shape(false,false);fp::require(initial(s),"LK initial must share formula");return {};
    case R::BottomL:shape(false,false);fp::require(s.left.count(Term::truth(false))!=0,"LK bottom-left");return {};
    case R::TopR:shape(false,false);fp::require(s.right.count(Term::truth(true))!=0,"LK top-right");return {};
    case R::EqualityR:shape(true,false);(void)side(false,Op::Equal);return {};
    case R::Weaken:throw fp::Error("weakening premise must be supplied");
    case R::Cut:{
        shape(true,false);auto a=s,z=s;a.right.insert(*n.principal);z.left.insert(*n.principal);return {a,z};
    }
    case R::AndL:{shape(true,false);auto p=side(true,Op::And);s.left.insert(p.args()[0]);s.left.insert(p.args()[1]);return {s};}
    case R::AndR:{shape(true,false);auto p=side(false,Op::And);auto a=s,z=s;a.right.insert(p.args()[0]);z.right.insert(p.args()[1]);return {a,z};}
    case R::OrL:{shape(true,false);auto p=side(true,Op::Or);auto a=s,z=s;a.left.insert(p.args()[0]);z.left.insert(p.args()[1]);return {a,z};}
    case R::OrR:{shape(true,false);auto p=side(false,Op::Or);s.right.insert(p.args()[0]);s.right.insert(p.args()[1]);return {s};}
    case R::ImpL:{shape(true,false);auto p=side(true,Op::Imp);auto a=s,z=s;a.right.insert(p.args()[0]);z.left.insert(p.args()[1]);return {a,z};}
    case R::ImpR:{shape(true,false);auto p=side(false,Op::Imp);s.left.insert(p.args()[0]);s.right.insert(p.args()[1]);return {s};}
    case R::NotL:{shape(true,false);auto p=side(true,Op::Not);s.right.insert(p.args()[0]);return {s};}
    case R::NotR:{shape(true,false);auto p=side(false,Op::Not);s.left.insert(p.args()[0]);return {s};}
    case R::ForallL:case R::ExistsR:case R::ForallR:case R::ExistsL:{
        shape(true,true);
        const bool left=n.rule==R::ForallL||n.rule==R::ExistsL;
        const bool forall=n.rule==R::ForallL||n.rule==R::ForallR;
        const bool eigen=n.rule==R::ForallR||n.rule==R::ExistsL;
        auto p=side(left,forall?Op::Forall:Op::Exists,!eigen);
        if(eigen){
            const auto& v=*n.witness;
            fp::require(v.op()==Op::Free&&fp::fresh(n.sequent.left,v,b)&&fp::fresh(n.sequent.right,v,b),"LK eigenvariable escapes");
        }
        auto x=fp::instantiate(p,*n.witness,b);
        (left?s.left:s.right).insert(x);return {s};
    }
    }
    throw fp::Error("unknown LK rule");
}
namespace detail {
inline fp::ProofId rup(nd::Arena& arena,fp::Judgment j,fp::Budget& b){
    auto proof=solvers::sat::generate_rup(j,b);fp::require(bool(proof),"LK propositional bridge failed");
    auto terms=fp::certificate_terms(j);
    return arena.derive({fp::Rule::RUP,{},std::move(terms),{},std::move(*proof)},std::move(j));
}
// Prove an exact target using existing premise derivations as discharged
// lemmas. Every connective on both sides is ordinary propositional logic.
inline fp::ProofId combine(nd::Arena& a,const fp::Context& context,const Term& target,
                           std::vector<fp::ProofId> ids,fp::Budget& b){
    auto assumptions=context;
    for(auto& id:ids){
        auto g=a.judgment(id).assumptions;
        for(const auto& p:g)if(!context.count(p))id=a.imp_intro(id,p);
        assumptions.insert(a.judgment(id).conclusion);
    }
    auto root=rup(a,{assumptions,target},b);
    // Duplicate lemma conclusions may be discharged only once.
    for(const auto& id:ids){
        const auto conclusion=a.judgment(id).conclusion;
        if(!context.count(conclusion)&&a.judgment(root).assumptions.count(conclusion))root=a.cut(id,root);
    }
    return a.weaken(root,context);
}
}
inline fp::Certificate replay(const fp::Theory& t,const Sequent& goal,const Derivation& d,
                              const fp::Policy& policy={},fp::Limits limits={}){
    fp::require(t.logic()==fp::Logic::ClassicalHOL&&policy.allow_classical,"LK requires classical HOL policy");
    fp::Budget b(limits);
    fp::require(!d.nodes.empty()&&d.root<d.nodes.size()&&d.nodes[d.root].sequent==goal,"LK root mismatch");
    fp::bounded(d.nodes.size()<=limits.nodes,"LK derivation node limit");
    std::vector<bool> live(d.nodes.size());live[d.root]=true;
    for(std::size_t k=d.nodes.size();k>0;--k){
        b.tick();
        for(auto id:d.nodes[k-1].premises){b.tick();fp::require(id<k-1,"LK forward premise");if(live[k-1])live[id]=true;}
    }
    fp::require(std::all_of(live.begin(),live.end(),[](bool x){return x;}),"LK dead derivation node");
    nd::Arena a(t,policy,limits);std::vector<fp::ProofId> checked;
    const auto falsity=Term::truth(false);
    for(const auto& n:d.nodes){
        b.tick();
        using R=Rule;
        if(n.rule==R::Weaken){
            validate(t,n.sequent,b);
            fp::require(n.premises.size()==1&&!n.principal&&!n.witness,"LK weakening shape");
            const auto& base=d.nodes[n.premises[0]].sequent;
            fp::require(std::includes(n.sequent.left.begin(),n.sequent.left.end(),base.left.begin(),base.left.end())&&
                        std::includes(n.sequent.right.begin(),n.sequent.right.end(),base.right.begin(),base.right.end()),"LK weakening removes formula");
        }else{
            auto expected=premises(t,n,b);
            fp::require(expected.size()==n.premises.size(),"LK premise count mismatch");
            for(std::size_t i=0;i<expected.size();++i)
                fp::require(expected[i]==d.nodes[n.premises[i]].sequent,"LK premise sequent mismatch");
        }
        const auto g=refutation_context(n.sequent,b);
        std::vector<fp::ProofId> ids;
        for(auto i:n.premises)ids.push_back(checked.at(i));
        fp::ProofId root=0;
        if(n.rule==R::EqualityR){
            auto eq=a.convert(n.principal->args()[0],n.principal->args()[1]);
            root=a.weaken(a.not_elim(a.assume(fp::negate(*n.principal)),eq),g);
        }else if(n.rule==R::ForallL){
            auto instance=a.forall_elim(a.assume(*n.principal),*n.witness);
            root=detail::combine(a,g,falsity,{ids[0],instance},b);
        }else if(n.rule==R::ExistsL){
            const auto inst=fp::instantiate(*n.principal,*n.witness,b);
            auto branch_g=g;branch_g.insert(inst);
            auto branch=a.weaken(ids[0],branch_g);
            root=a.exists_elim(a.assume(*n.principal),branch,*n.witness);
            root=a.weaken(root,g);
        }else if(n.rule==R::ForallR||n.rule==R::ExistsR){
            const auto inst=fp::instantiate(*n.principal,*n.witness,b);
            auto child_g=a.judgment(ids[0]).assumptions;
            child_g.erase(fp::negate(inst));
            auto instance=detail::combine(a,child_g,inst,{ids[0]},b);
            auto quant=n.rule==R::ForallR?a.forall_intro(instance,*n.witness):a.exists_intro(instance,*n.principal,*n.witness);
            root=a.not_elim(a.assume(fp::negate(*n.principal)),quant);
            root=a.weaken(root,g);
        }else root=detail::combine(a,g,falsity,std::move(ids),b);
        fp::require(a.judgment(root)==fp::Judgment{g,falsity},"LK refutation translation mismatch");
        checked.push_back(root);
    }
    auto root=detail::combine(a,goal.left,disjunction(goal.right,b),{checked[d.root]},b);
    return a.certificate(root);
}
struct Result {fp::Status status=fp::Status::Unknown;std::optional<Derivation> derivation;std::optional<fp::Certificate> certificate;std::string detail;};
class Search {
    fp::Theory theory_;fp::Policy policy_;fp::Limits limits_;Options options_;
    fp::Budget b_;std::vector<Node> nodes_;std::set<Sequent> active_;
    std::size_t fresh_=0;
    bool search_limited_=false;
    std::vector<Term> witnesses(const Sequent& s,const fp::Type& type){
        std::set<Term> terms;
        auto add=[&](const Term& x){
            b_.tick();
            if(x.type()!=type||terms.count(x))return;
            if(terms.size()==options_.witness_limit){search_limited_=true;return;}
            terms.insert(x);
        };
        auto visit=[&](auto&& self,const Term& x,std::size_t depth)->void{
            b_.tick();b_.depth(depth);
            // These subterms are outside binders and have no loose variables.
            // In particular, keep applications such as f(a) as witnesses.
            add(x);
            if(!fp::is_binder(x.op()))for(const auto& a:x.args())self(self,a,depth+1);
        };
        for(const auto& x:options_.witnesses)add(x);
        for(const auto& x:s.left)visit(visit,x,1);
        for(const auto& x:s.right)visit(visit,x,1);
        for(const auto& x:theory_.constants()){b_.tick();if(x.second==type)add(Term::constant(x.first,type));}
        if(type==fp::Type::boolean()){add(Term::truth(false));add(Term::truth(true));}
        else if(fp::numeric(type.kind()))add(Term::number(fp::Integer(0),type));
        // HOL types are inhabited; arbitrary fresh free variable is a legal
        // witness, unlike an unbound de Bruijn variable.
        if(terms.empty())add(fresh(s,type));
        return {terms.begin(),terms.end()};
    }
    Term fresh(const Sequent& s,const fp::Type& type){
        for(;;){
            b_.tick();auto term=Term::free("$lk"+std::to_string(fresh_++),type);
            if(fp::fresh(s.left,term,b_)&&fp::fresh(s.right,term,b_))return term;
        }
    }
    std::optional<std::size_t> visit(const Sequent& s,std::size_t depth){
        b_.tick();
        if(depth>limits_.depth){search_limited_=true;return {};}
        if(!active_.insert(s).second)return {};
        struct Erase{std::set<Sequent>& set;const Sequent& value;~Erase(){set.erase(value);}} erase{active_,s};
        auto try_rule=[&](Rule r,std::optional<Term> p={},std::optional<Term> w={})->std::optional<std::size_t>{
            b_.tick();
            Node node{r,s,{},p,w};auto ps=premises(theory_,node,b_);
            const auto checkpoint=nodes_.size();
            for(const auto& sub:ps){
                auto id=visit(sub,depth+1);
                if(!id){nodes_.erase(nodes_.begin()+static_cast<std::ptrdiff_t>(checkpoint),nodes_.end());return {};}
                node.premises.push_back(*id);
            }
            fp::bounded(nodes_.size()<limits_.nodes,"LK search DAG limit");
            nodes_.push_back(std::move(node));return nodes_.size()-1;
        };
        using R=Rule;
        if(initial(s))return try_rule(R::Initial);
        if(s.left.count(Term::truth(false)))return try_rule(R::BottomL);
        if(s.right.count(Term::truth(true)))return try_rule(R::TopR);
        for(const auto& x:s.right)if(x.op()==Op::Equal&&fp::normalize(theory_,x.args()[0],b_)==fp::normalize(theory_,x.args()[1],b_))return try_rule(R::EqualityR,x);
        // Invertible phase. Propositional rules and eigenvariable rules
        // can be applied eagerly without losing classical provability.
        for(const auto& x:s.left){
            switch(x.op()){
            case Op::And:return try_rule(R::AndL,x);
            case Op::Or:return try_rule(R::OrL,x);
            case Op::Imp:return try_rule(R::ImpL,x);
            case Op::Not:return try_rule(R::NotL,x);
            case Op::Exists:return try_rule(R::ExistsL,x,fresh(s,x.binder_type()));
            default:break;
            }
        }
        for(const auto& x:s.right){
            switch(x.op()){
            case Op::And:return try_rule(R::AndR,x);
            case Op::Or:return try_rule(R::OrR,x);
            case Op::Imp:return try_rule(R::ImpR,x);
            case Op::Not:return try_rule(R::NotR,x);
            case Op::Forall:return try_rule(R::ForallR,x,fresh(s,x.binder_type()));
            default:break;
            }
        }
        // Focus phase: repeated quantifier instantiation retains principal.
        for(const auto& x:s.left)if(x.op()==Op::Forall)
            for(const auto& w:witnesses(s,x.binder_type()))if(auto id=try_rule(R::ForallL,x,w))return id;
        for(const auto& x:s.right)if(x.op()==Op::Exists)
            for(const auto& w:witnesses(s,x.binder_type()))if(auto id=try_rule(R::ExistsR,x,w))return id;
        return {};
    }
public:
    Search(fp::Theory t,Options options={},fp::Policy policy={},fp::Limits limits={})
        :theory_(std::move(t)),policy_(std::move(policy)),limits_(limits),options_(std::move(options)),b_(limits){}
    Result prove(const Sequent& s){
        b_=fp::Budget(limits_);nodes_.clear();active_.clear();fresh_=0;search_limited_=false;
        try{
            fp::require(theory_.logic()==fp::Logic::ClassicalHOL&&policy_.allow_classical,"LK requires classical HOL");
            validate(theory_,s,b_);
            fp::bounded(options_.witness_limit<=limits_.nodes&&options_.witnesses.size()<=limits_.nodes,
                        "LK witness limit");
            for(const auto& witness:options_.witnesses){
                fp::require(!witness.contains_local(),"unelaborated LK witness");
                theory_.validate(witness,b_);
            }
            auto id=visit(s,1);
            if(!id&&search_limited_)return {fp::Status::ResourceLimit,{},{},"LK search depth or witness limit"};
            if(!id)return {};
            Derivation d{std::move(nodes_),*id};auto local=limits_;local.steps-=b_.used();
            auto cert=replay(theory_,s,d,policy_,local);
            return {fp::Status::Checked,std::move(d),std::move(cert),"LK derivation replayed"};
        }catch(const fp::Error& e){return {e.status(),{},{},e.what()};}
        catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,{},{},"allocation failure"};}
    }
};
inline fp::Tactic tactic(Options options={}){
    return [options=std::move(options)](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        if(t.logic()!=fp::Logic::ClassicalHOL||!p.allow_classical)return {};
        auto r=Search(t,options,p,l).prove({j.assumptions,{j.conclusion}});
        if(r.status==fp::Status::ResourceLimit)throw fp::Error(r.detail,r.status);
        return std::move(r.certificate);
    };
}

}
