#pragma once
#include "../NaturalDeduction/NaturalDeduction.hpp"

namespace henpeck::algorithms::sequent {
namespace fp = Firestone::proof;
namespace nd = henpeck::algorithms::natural_deduction;

enum class Rule {
    Initial, TopR, BottomL, IdentityR,
    ImpR, AndR, NotR, ForallR,
    AndL, OrL, ExistsL,
    OrR1, OrR2, ExistsR, ImpL, NotL, ForallL,
    ClassicalSplit, Cut
};
enum class Phase { Close, Invertible, Focus, ReplayOnly };
inline Phase phase(Rule r){
    switch(r){
    case Rule::Initial:case Rule::TopR:case Rule::BottomL:case Rule::IdentityR:return Phase::Close;
    case Rule::ImpR:case Rule::AndR:case Rule::NotR:case Rule::ForallR:case Rule::AndL:case Rule::OrL:case Rule::ExistsL:return Phase::Invertible;
    case Rule::Cut:return Phase::ReplayOnly;
    default:return Phase::Focus;
    }
}
struct Node {
    Rule rule;
    fp::Judgment judgment;
    std::vector<std::size_t> premises;
    std::optional<fp::Term> principal;
    std::optional<fp::Term> witness;
};
struct Derivation {std::vector<Node> nodes;std::size_t root;};
struct Options {
    bool classical=false;
    std::vector<fp::Term> witnesses;
    std::size_t witness_limit=64;
    std::size_t classical_atom_limit=16;
};
struct Stats {std::size_t goals=0, invertible=0, focused=0, closed=0, backtracks=0;};
struct Result {
    fp::Status status=fp::Status::Unknown;
    std::optional<Derivation> derivation;
    std::optional<fp::Certificate> certificate;
    Stats stats;
    std::string detail;
};

inline fp::Context plus(fp::Context g,const fp::Term& p){g.insert(p);return g;}

// Independent replay of the explicit sequent certificate. Each premise
// must match the exact sequent prescribed by that rule. Translation to
// natural deduction uses only LibProof rules (no proof-search oracle).
inline fp::Certificate replay(const fp::Theory& t,const fp::Judgment& goal,
                              const Derivation& d,const fp::Policy& policy={},fp::Limits limits={}){
    fp::Budget b(limits);
    fp::require(!d.nodes.empty()&&d.root<d.nodes.size(),"invalid sequent root");
    fp::bounded(d.nodes.size()<=limits.nodes,"sequent DAG limit");
    fp::require(d.nodes[d.root].judgment==goal,"sequent root claim mismatch");
    std::vector<bool> live(d.nodes.size(),false);live[d.root]=true;
    for(std::size_t i=d.nodes.size();i>0;--i){
        b.tick();const auto& n=d.nodes[i-1];
        for(auto p:n.premises){b.tick();fp::require(p<i-1,"forward sequent edge");if(live[i-1])live[p]=true;}
    }
    fp::require(std::all_of(live.begin(),live.end(),[](bool x){return x;}),"unreachable sequent nodes");
    nd::Arena a(t,policy,limits);
    std::vector<fp::ProofId> ids;
    for(const auto& n:d.nodes){
        b.tick();t.validate(n.judgment,b);
        const auto& g=n.judgment.assumptions;const auto& c=n.judgment.conclusion;
        auto shape=[&](std::size_t k,bool principal,bool witness){
            fp::require(n.premises.size()==k&&bool(n.principal)==principal&&bool(n.witness)==witness,"sequent rule arity");
            if(n.principal){
                fp::require(!n.principal->contains_local(),"elaborator local in sequent principal");
                t.proposition(*n.principal,b);
            }
            if(n.witness){
                fp::require(!n.witness->contains_local(),"elaborator local in sequent witness");
                t.validate(*n.witness,b);
            }
        };
        auto child=[&](std::size_t k,const fp::Judgment& expected){
            auto id=n.premises.at(k);
            fp::require(d.nodes[id].judgment==expected,"sequent premise mismatch");
            return ids.at(id);
        };
        auto left=[&](fp::Op op)->const fp::Term&{
            fp::require(n.principal&&g.count(*n.principal)&&n.principal->op()==op,"invalid sequent principal");
            return *n.principal;
        };
        fp::ProofId root=0;
        switch(n.rule){
        case Rule::Initial:
            shape(0,false,false);fp::require(g.count(c),"initial sequent lacks hypothesis");root=a.assume(c);break;
        case Rule::TopR:
            shape(0,false,false);fp::require(c.op()==fp::Op::True,"top-right conclusion");root=a.truth();break;
        case Rule::BottomL:
            shape(0,false,false);fp::require(g.count(fp::Term::truth(false)),"bottom-left hypothesis");
            root=a.false_elim(a.assume(fp::Term::truth(false)),c);break;
        case Rule::IdentityR:
            shape(0,false,false);fp::require(c.op()==fp::Op::Equal,"identity-right conclusion");
            root=a.convert(c.args()[0],c.args()[1]);break;
        case Rule::ImpR:{
            shape(1,false,false);fp::require(c.op()==fp::Op::Imp,"implication-right conclusion");
            auto x=child(0,{plus(g,c.args()[0]),c.args()[1]});root=a.imp_intro(x,c.args()[0]);break;}
        case Rule::NotR:{
            shape(1,false,false);fp::require(c.op()==fp::Op::Not,"negation-right conclusion");
            root=a.not_intro(child(0,{plus(g,c.args()[0]),fp::Term::truth(false)}),c.args()[0]);break;}
        case Rule::AndR:{
            shape(2,false,false);fp::require(c.op()==fp::Op::And,"and-right conclusion");
            auto l=child(0,{g,c.args()[0]}),r=child(1,{g,c.args()[1]});root=a.and_intro(l,r);break;}
        case Rule::OrR1:case Rule::OrR2:{
            shape(1,false,false);fp::require(c.op()==fp::Op::Or,"or-right conclusion");
            bool l=n.rule==Rule::OrR1;
            root=a.or_intro(child(0,{g,c.args()[l?0:1]}),c.args()[l?1:0],l);break;}
        case Rule::ForallR:{
            shape(1,false,true);fp::require(c.op()==fp::Op::Forall,"forall-right conclusion");
            const auto& v=*n.witness;fp::require(v.op()==fp::Op::Free&&fp::fresh(g,v,b)&&!fp::occurs_free(c,v,b),"forall-right eigenvariable escape");
            root=a.forall_intro(child(0,{g,fp::instantiate(c,v,b)}),v);break;}
        case Rule::ExistsR:{
            shape(1,false,true);fp::require(c.op()==fp::Op::Exists,"exists-right conclusion");
            const auto& w=*n.witness;root=a.exists_intro(child(0,{g,fp::instantiate(c,w,b)}),c,w);break;}
        case Rule::AndL:{
            shape(1,true,false);const auto& p=left(fp::Op::And);
            auto x=p.args()[0],y=p.args()[1];auto gamma=plus(plus(g,x),y);
            auto r=child(0,{gamma,c});
            // Only discharge hypotheses which were added by this rule.
            // If x == y, discharge exactly once.
            std::vector<std::pair<fp::Term,bool>> absent;
            if(!g.count(x))absent.emplace_back(x,true);
            if(!g.count(y)&&y!=x)absent.emplace_back(y,false);
            for(auto i=absent.rbegin();i!=absent.rend();++i)r=a.imp_intro(r,i->first);
            for(const auto& i:absent)r=a.imp_elim(r,a.and_elim(a.assume(p),i.second));
            root=r;break;}
        case Rule::OrL:{
            shape(2,true,false);const auto& p=left(fp::Op::Or);
            auto l=child(0,{plus(g,p.args()[0]),c}),r=child(1,{plus(g,p.args()[1]),c});
            root=a.or_elim(a.assume(p),l,r);break;}
        case Rule::ImpL:{
            shape(2,true,false);const auto& p=left(fp::Op::Imp);
            auto l=child(0,{g,p.args()[0]}),r=child(1,{plus(g,p.args()[1]),c});
            if(g.count(p.args()[1]))root=r;
            else root=a.imp_elim(a.imp_intro(r,p.args()[1]),a.imp_elim(a.assume(p),l));
            break;}
        case Rule::NotL:{
            shape(1,true,false);const auto& p=left(fp::Op::Not);
            root=a.false_elim(a.not_elim(a.assume(p),child(0,{g,p.args()[0]})),c);break;}
        case Rule::ForallL:{
            shape(1,true,true);const auto& p=left(fp::Op::Forall);const auto& w=*n.witness;
            auto x=fp::instantiate(p,w,b);auto r=child(0,{plus(g,x),c});
            root=g.count(x)?r:a.imp_elim(a.imp_intro(r,x),a.forall_elim(a.assume(p),w));break;}
        case Rule::ExistsL:{
            shape(1,true,true);const auto& p=left(fp::Op::Exists);const auto& v=*n.witness;
            fp::require(v.op()==fp::Op::Free&&fp::fresh(g,v,b)&&!fp::occurs_free(c,v,b),"exists-left eigenvariable escape");
            auto x=fp::instantiate(p,v,b);
            root=a.exists_elim(a.assume(p),child(0,{plus(g,x),c}),v);break;}
        case Rule::ClassicalSplit:{
            shape(2,true,false);const auto& p=*n.principal;
            auto l=child(0,{plus(g,p),c}),r=child(1,{plus(g,fp::negate(p)),c});
            root=a.or_elim(a.excluded_middle(p),l,r);break;}
        case Rule::Cut:{
            shape(2,true,false);const auto& lemma=*n.principal;
            auto proof=child(0,{g,lemma}),branch=child(1,{plus(g,lemma),c});
            root=a.cut(proof,branch);break;}
        default:throw fp::Error("unknown sequent rule");
        }
        root=a.weaken(root,g);
        fp::require(a.judgment(root)==n.judgment,"compiled sequent conclusion mismatch");
        ids.push_back(root);
    }
    return a.certificate(ids[d.root]);
}

// Focused search over persistent set contexts. Invertible rules are processed
// first. Left rules retain their principal, with cycle checks and an explicit
// witness pool; this is a bounded G-style search, not a complete FOL prover.
class Search {
    fp::Theory theory_;fp::Policy policy_;fp::Limits limits_;Options options_;fp::Budget b_;
    Stats stats_;
    std::vector<Node> nodes_;
    std::set<std::pair<fp::Context,fp::Term>> active_;
    using Expanded=std::set<fp::Term>;
    bool depth_limited_=false;
    std::size_t add(Rule r,const fp::Judgment& j,std::vector<std::size_t> ps={},
                    std::optional<fp::Term> p={},std::optional<fp::Term> w={}){
        b_.tick();fp::bounded(nodes_.size()<limits_.nodes,"sequent proof node limit");
        auto ph=phase(r);
        if(ph==Phase::Close)++stats_.closed;
        else if(ph==Phase::Invertible)++stats_.invertible;
        else if(ph==Phase::Focus)++stats_.focused;
        nodes_.push_back({r,j,std::move(ps),std::move(p),std::move(w)});return nodes_.size()-1;
    }
    void collect(const fp::Term& t,std::set<fp::Term>& result){
        b_.tick();
        if(fp::is_binder(t.op())||t.op()==fp::Op::Bound)return;
        if(t.type().kind()!=fp::Sort::Arrow)result.insert(t);
        fp::bounded(result.size()<=limits_.nodes,"witness term pool limit");
        for(const auto& a:t.args())collect(a,result);
    }
    std::vector<fp::Term> witnesses(const fp::Judgment& j,const fp::Type& type){
        std::set<fp::Term> observed;
        collect(j.conclusion,observed);for(const auto& t:j.assumptions)collect(t,observed);
        std::vector<fp::Term> result;
        std::set<fp::Term> emitted;
        const auto append=[&](const fp::Term& w){
            b_.tick();
            if(w.type()!=type||!emitted.insert(w).second)return;
            if(result.size()==options_.witness_limit){depth_limited_=true;return;}
            result.push_back(w);
        };
        for(const auto& w:options_.witnesses)append(w);
        // Prefer live eigenvariables and other terms from hypotheses, not a
        // new unconstrained witness on every recursive left-instantiation.
        for(const auto& w:observed)if(w.op()==fp::Op::Free||w.op()==fp::Op::Constant)append(w);
        for(const auto& w:observed)append(w);
        if(result.empty()){
            if(type==fp::Type::natural())append(fp::natural(0));
            else if(type==fp::Type::integer())append(fp::integer(0));
            else if(type==fp::Type::boolean()){append(fp::Term::truth(true));append(fp::Term::truth(false));}
            else append(fresh(j,type));
        }
        return result;
    }
    fp::Term fresh(const fp::Judgment& j,const fp::Type& ty){
        std::set<fp::Term> avoid;fp::collect_free(j.conclusion,avoid,b_);
        for(const auto& h:j.assumptions)fp::collect_free(h,avoid,b_);
        for(const auto& w:options_.witnesses)fp::collect_free(w,avoid,b_);
        for(std::size_t i=0;;++i){b_.tick();auto v=fp::Term::free("$seq"+std::to_string(i),ty);if(!avoid.count(v))return v;}
    }
    std::optional<std::size_t> solve(const fp::Judgment& j,Expanded expanded,std::size_t depth){
        b_.tick();++stats_.goals;
        if(depth>limits_.depth){depth_limited_=true;return {};}
        auto key=std::make_pair(j.assumptions,j.conclusion);
        if(!active_.insert(key).second)return {};
        struct Erase {decltype(active_)& active;decltype(key) key_;~Erase(){active.erase(key_);}} guard{active_,key};
        const auto& g=j.assumptions;const auto& c=j.conclusion;
        if(g.count(c))return add(Rule::Initial,j);
        if(c.op()==fp::Op::True)return add(Rule::TopR,j);
        if(g.count(fp::Term::truth(false)))return add(Rule::BottomL,j);
        if(c.op()==fp::Op::Equal&&fp::definitionally_equal(theory_,c.args()[0],c.args()[1],b_))return add(Rule::IdentityR,j);
        auto attempt=[&](Rule r,std::vector<fp::Judgment> goals,std::optional<fp::Term> p={},std::optional<fp::Term> w={},Expanded seen={})->std::optional<std::size_t>{
            auto mark=nodes_.size();std::vector<std::size_t> ps;
            seen.insert(expanded.begin(),expanded.end());
            for(const auto& sub:goals){
                auto x=solve(sub,seen,depth+1);
                if(!x){nodes_.erase(nodes_.begin()+static_cast<std::ptrdiff_t>(mark),nodes_.end());++stats_.backtracks;return {};}
                ps.push_back(*x);
            }
            return add(r,j,std::move(ps),std::move(p),std::move(w));
        };
        // Asynchronous/invertible phase: no focus choice when one applies.
        switch(c.op()){
        case fp::Op::Imp:return attempt(Rule::ImpR,{{plus(g,c.args()[0]),c.args()[1]}});
        case fp::Op::Not:return attempt(Rule::NotR,{{plus(g,c.args()[0]),fp::Term::truth(false)}});
        case fp::Op::And:return attempt(Rule::AndR,{{g,c.args()[0]},{g,c.args()[1]}});
        case fp::Op::Forall:{
            auto v=fresh(j,c.binder_type());return attempt(Rule::ForallR,{{g,fp::instantiate(c,v,b_)}},{},v);}
        default:break;
        }
        for(const auto& p:g){
            b_.tick();
            if(p.op()==fp::Op::And){
                auto gamma=plus(plus(g,p.args()[0]),p.args()[1]);
                if(gamma!=g)return attempt(Rule::AndL,{{gamma,c}},p);
            }else if(p.op()==fp::Op::Or&&!g.count(p.args()[0])&&!g.count(p.args()[1])){
                return attempt(Rule::OrL,{{plus(g,p.args()[0]),c},{plus(g,p.args()[1]),c}},p);
            }else if(p.op()==fp::Op::Exists&&!expanded.count(p)){
                auto v=fresh(j,p.binder_type());
                auto x=fp::instantiate(p,v,b_);
                if(!g.count(x))return attempt(Rule::ExistsL,{{plus(g,x),c}},p,v,{p});
            }
        }
        // Synchronous/focus phase: explore noninvertible choices.
        if(c.op()==fp::Op::Or){
            if(auto x=attempt(Rule::OrR1,{{g,c.args()[0]}}))return x;
            if(auto x=attempt(Rule::OrR2,{{g,c.args()[1]}}))return x;
        }
        if(c.op()==fp::Op::Exists)
            for(const auto& w:witnesses(j,c.binder_type()))
                if(auto x=attempt(Rule::ExistsR,{{g,fp::instantiate(c,w,b_)}},{},w))return x;
        for(const auto& p:g){
            b_.tick();
            if(p.op()==fp::Op::Imp&&!g.count(p.args()[1])){
                if(auto x=attempt(Rule::ImpL,{{g,p.args()[0]},{plus(g,p.args()[1]),c}},p))return x;
            }else if(p.op()==fp::Op::Not){
                if(auto x=attempt(Rule::NotL,{{g,p.args()[0]}},p))return x;
            }else if(p.op()==fp::Op::Forall){
                for(const auto& w:witnesses(j,p.binder_type())){
                    auto x=fp::instantiate(p,w,b_);
                    if(!g.count(x))if(auto r=attempt(Rule::ForallL,{{plus(g,x),c}},p,w))return r;
                }
            }
        }
        if(options_.classical&&policy_.allow_classical&&theory_.logic()==fp::Logic::ClassicalHOL){
            std::set<fp::Term> pool;collect(c,pool);for(const auto& p:g)collect(p,pool);
            std::size_t n=0;
            for(const auto& p:pool){
                b_.tick();
                if(p.type()!=fp::Type::boolean()||p.op()==fp::Op::True||p.op()==fp::Op::False||p.op()==fp::Op::Not||
                   p.op()==fp::Op::Imp||p.op()==fp::Op::And||p.op()==fp::Op::Or||g.count(p)||g.count(fp::negate(p)))continue;
                if(n++==options_.classical_atom_limit){depth_limited_=true;break;}
                if(auto r=attempt(Rule::ClassicalSplit,{{plus(g,p),c},{plus(g,fp::negate(p)),c}},p))return r;
            }
        }
        return {};
    }
public:
    Search(fp::Theory t,fp::Policy p={},fp::Limits l={},Options options={})
        :theory_(std::move(t)),policy_(std::move(p)),limits_(l),options_(std::move(options)),b_(l){}
    Result prove(const fp::Judgment& goal){
        b_=fp::Budget(limits_);stats_={};nodes_.clear();active_.clear();depth_limited_=false;
        try{
            theory_.validate(goal,b_);
            fp::bounded(options_.witnesses.size()<=limits_.nodes,"supplied witness limit");
            for(const auto& w:options_.witnesses){
                fp::require(!w.contains_local(),"elaborator local in supplied sequent witness");
                theory_.validate(w,b_);
            }
            auto root=solve(goal,{},1);
            if(!root)return {depth_limited_?fp::Status::ResourceLimit:fp::Status::Unknown,{},{},stats_,"bounded search found no derivation"};
            Derivation d{std::move(nodes_),*root};auto cert=replay(theory_,goal,d,policy_,limits_);
            auto checked=fp::Kernel().check(theory_,cert,policy_,limits_);
            if(!checked)throw fp::Error(checked.diagnostic.message,checked.diagnostic.status);
            return {checked.theorem->status(),std::move(d),std::move(cert),stats_,"replayed exact sequent"};
        }catch(const fp::Error& e){return {e.status(),{},{},stats_,e.what()};}
    }
};
inline fp::Tactic tactic(Options options={}){
    return [options=std::move(options)](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l){
        return Search(t,p,l,options).prove(j).certificate;
    };
}
}
