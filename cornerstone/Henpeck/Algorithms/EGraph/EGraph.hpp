#pragma once
#include "../Rewriting/Rewriting.hpp"
#include <functional>
#include <tuple>

namespace henpeck::algorithms::egraph {
namespace fp=Firestone::proof;
using Id=congruence::Id;
using Env=std::map<fp::Term,Id>;

class Equation {
    fp::Term left_,right_;
    std::vector<fp::Term> params_;
    fp::Certificate evidence_;
    Equation(fp::Term a,fp::Term b,std::vector<fp::Term> vars,fp::Certificate cert)
        :left_(std::move(a)),right_(std::move(b)),params_(std::move(vars)),evidence_(std::move(cert)){}
public:
    const auto& left()const{return left_;}const auto& right()const{return right_;}
    const auto& parameters()const{return params_;}const auto& evidence()const{return evidence_;}
    static Equation admit(const fp::Theory& t,fp::Certificate cert,const fp::Context& context,fp::Budget& b,const fp::Policy& p={}){
        fp::require(std::includes(context.begin(),context.end(),cert.claim.assumptions.begin(),cert.claim.assumptions.end()),"e-graph equation assumption mismatch");
        auto checked=fp::Kernel().check(t,cert,p,b.limits());
        if(!checked)throw fp::Error(checked.diagnostic.message,checked.diagnostic.status);
        b.tick(checked.steps);
        auto term=cert.claim.conclusion;
        std::set<fp::Term> used;fp::collect_free(term,used,b);
        for(const auto& a:context)fp::collect_free(a,used,b);
        std::vector<fp::Term> vars;
        while(term.op()==fp::Op::Forall){
            auto v=rewriting::fresh(term.binder_type(),used,b);
            vars.push_back(v);term=fp::instantiate(term,v,b);
        }
        fp::require(term.op()==fp::Op::Equal,"e-graph rule must be equality");
        std::set<fp::Term> params(vars.begin(),vars.end());std::map<fp::Term,std::size_t> counts;
        rewriting::variables(term.args()[0],params,counts,b);
        rewriting::variables(term.args()[1],params,counts,b);
        return Equation(term.args()[0],term.args()[1],std::move(vars),std::move(cert));
    }
    static Equation assumption(const fp::Theory& t,const fp::Term& equation,const fp::Context& context,fp::Budget& b,const fp::Policy& p={}){
        fp::require(context.count(equation)!=0,"e-graph assumption unavailable");
        auto cert=fp::certificate(t,{{fp::Rule::Assume,{}, {equation}}},0,{{equation},equation},b.limits());
        return admit(t,std::move(cert),context,b,p);
    }
    // A direction is legal only when all variables are bound by e-matching
    // the source. This includes variables of a vacuous universal.
    bool direction(bool reverse,fp::Budget& b)const{
        std::set<fp::Term> vars(params_.begin(),params_.end());std::map<fp::Term,std::size_t> counts;
        rewriting::variables(reverse?right_:left_,vars,counts,b);
        return std::all_of(vars.begin(),vars.end(),[&](const auto& v){return counts.count(v)!=0;});
    }
    fp::Certificate instantiate(const fp::Theory& t,const fp::Context& context,const fp::Substitution& env,bool reverse,fp::Budget& b,const fp::Policy& p={})const{
        congruence::ProofArena arena(t,b,p);
        auto root=arena.import(evidence_,context);
        for(const auto& v:params_){
            auto it=env.find(v);fp::require(it!=env.end(),"e-graph instantiation parameter missing");
            root=arena.add({fp::Rule::ForallElim,{root},{it->second}});
        }
        auto l=fp::substitute(left_,env,b),r=fp::substitute(right_,env,b);
        if(reverse){root=arena.add({fp::Rule::Sym,{root}});std::swap(l,r);}
        return arena.finish(root,{context,fp::equal(l,r)});
    }
};

struct SaturationLimits {std::size_t rounds=12,nodes=4096,matches=4096;};
enum class Directions {Forward,Reverse,Both};
enum class SaturationStatus {Saturated,GoalReached,RoundLimit,NodeLimit,MatchLimit,ResourceLimit};
struct Saturation {SaturationStatus status;std::size_t rounds,matches,nodes,classes;};
struct Extraction {fp::Term term;std::uint64_t cost;fp::Certificate proof;};
using Cost=std::function<std::uint64_t(const fp::Term&)>;

// The concrete-term witness table is separate from the canonical e-node
// index. Each e-node has one admitted witness, and child links reference
// canonical e-classes. Congruence closure maintains both union-find and
// replayable equality reasons; class identities alone never admit proof.
class EGraph {
    struct Key{
        fp::Op op;fp::Type type;std::string leaf;std::vector<Id> children;
        friend bool operator<(const Key& a,const Key& b){
            return std::tie(a.op,a.type,a.leaf,a.children)<std::tie(b.op,b.type,b.leaf,b.children);
        }
    };
    struct ENode{Id witness;Key key;};
    using Index=std::map<Id,std::vector<ENode>>;
    struct MatchLimit {};
    fp::Theory theory_;fp::Context context_;fp::Policy policy_;
    fp::Budget budget_;
    congruence::Closure closure_;
    SaturationLimits cap_;
    struct Entry{Equation equation;Directions direction;};
    std::vector<Entry> equations_;

    Index index(){
        closure_.rebuild();
        Index result;std::map<Key,Id> intern;
        const auto count=closure_.size();
        for(Id id=0;id<count;++id){
            budget_.tick();const auto& term=closure_.term(id);
            std::vector<Id> children;
            for(auto child:closure_.children(id))children.push_back(closure_.representative(child));
            Key key{term.op(),term.type(),children.empty()?term.key():std::string{},std::move(children)};
            auto rep=closure_.representative(id);
            auto it=intern.find(key);
            if(it!=intern.end()){
                fp::require(it->second==rep,"e-graph congruence rebuild mismatch");continue;
            }
            intern.emplace(key,rep);
            result[rep].push_back({id,std::move(key)});
        }
        return result;
    }
    std::vector<Env> matches(const fp::Term& pattern,Id ec,const Index& idx,
                             const std::set<fp::Term>& parameters,const Env& env,std::size_t depth=1){
        budget_.tick();budget_.depth(depth);
        const auto& nodes=idx.at(ec);
        if(nodes.front().key.type!=pattern.type())return {};
        if(parameters.count(pattern)){
            auto i=env.find(pattern);
            if(i!=env.end())return i->second==ec?std::vector<Env>{env}:std::vector<Env>{};
            auto result=env;result.emplace(pattern,ec);return {std::move(result)};
        }
        std::vector<Env> out;
        for(const auto& n:nodes){
            budget_.tick();
            if(n.key.op!=pattern.op())continue;
            if(pattern.args().empty()||fp::is_binder(pattern.op())){
                if(closure_.term(n.witness)==pattern)out.push_back(env);
                continue;
            }
            if(n.key.children.size()!=pattern.args().size())continue;
            std::vector<Env> current{env};
            for(std::size_t i=0;i<pattern.args().size();++i){
                std::vector<Env> next;
                for(const auto& e:current){
                    auto nested=matches(pattern.args()[i],n.key.children[i],idx,parameters,e,depth+1);
                    if(nested.size()>cap_.matches-next.size())throw MatchLimit{};
                    next.insert(next.end(),std::make_move_iterator(nested.begin()),std::make_move_iterator(nested.end()));
                }
                current=std::move(next);if(current.empty())break;
            }
            if(current.size()>cap_.matches-out.size())throw MatchLimit{};
            out.insert(out.end(),std::make_move_iterator(current.begin()),std::make_move_iterator(current.end()));
        }
        return out;
    }
    // Count distinct missing witnesses before mutation.
    std::size_t new_nodes(const fp::Term& a,const fp::Term& b){
        std::set<fp::Term> known;
        std::size_t n=0;
        std::function<void(const fp::Term&)> visit=[&](const fp::Term& t){
            budget_.tick();if(closure_.contains(t)||!known.insert(t).second)return;
            ++n;
            if(!fp::is_binder(t.op()))for(const auto& c:t.args())visit(c);
        };
        visit(a);visit(b);return n;
    }
public:
    explicit EGraph(fp::Theory t,fp::Context context={},fp::Policy p={},fp::Limits limits={},SaturationLimits cap={})
        :theory_(std::move(t)),context_(std::move(context)),policy_(std::move(p)),budget_(limits),
         closure_(theory_,context_,policy_,limits),cap_(cap){
        fp::bounded(closure_.size()<=cap_.nodes,"initial e-graph node limit");
    }
    void add(Equation eq,Directions direction=Directions::Both){
        // Re-admit in our theory/policy; no borrowed authority.
        fp::bounded(equations_.size()<budget_.limits().nodes,"e-graph rule count");
        equations_.push_back({Equation::admit(theory_,eq.evidence(),context_,budget_,policy_),direction});
    }
    Id add(const fp::Term& t){
        fp::bounded(new_nodes(t,t)<=cap_.nodes-closure_.size(),"e-graph node cap");
        return closure_.add(t);
    }
    bool equivalent(Id a,Id b){return closure_.equivalent(a,b);}
    std::optional<fp::Certificate> explain(Id a,Id b){return closure_.explain(a,b);}
    Saturation saturate(std::optional<std::pair<Id,Id>> stop={}){
        Saturation out{SaturationStatus::RoundLimit,0,0,closure_.size(),0};
        const auto report=[&](SaturationStatus status){
            auto stats=closure_.stats();out.status=status;out.nodes=stats.terms;out.classes=stats.terms-stats.unions;
            return out;
        };
        try{
            if(stop&&closure_.equivalent(stop->first,stop->second))return report(SaturationStatus::GoalReached);
            for(std::size_t round=0;round<cap_.rounds;++round){
                auto idx=index();out.classes=idx.size();out.rounds=round+1;
                auto before=closure_.stats();bool changed=false;
                for(const auto& entry:equations_)for(bool reverse:{false,true}){
                    if((reverse&&entry.direction==Directions::Forward)||(!reverse&&entry.direction==Directions::Reverse))continue;
                    const auto& eq=entry.equation;
                    if(!eq.direction(reverse,budget_))continue;
                    const auto& from=reverse?eq.right():eq.left();const auto& to=reverse?eq.left():eq.right();
                    std::set<fp::Term> params(eq.parameters().begin(),eq.parameters().end());
                    for(const auto& item:idx){
                        auto found=matches(from,item.first,idx,params,{});
                        for(const auto& env:found){
                            if(out.matches>=cap_.matches)return report(SaturationStatus::MatchLimit);
                            ++out.matches;
                            fp::Substitution subst;
                            for(const auto& v:env)subst.emplace(v.first,closure_.term(v.second));
                            auto l=fp::substitute(from,subst,budget_),r=fp::substitute(to,subst,budget_);
                            if(new_nodes(l,r)>cap_.nodes-closure_.size()){
                                return report(SaturationStatus::NodeLimit);
                            }
                            auto a=closure_.add(l),b=closure_.add(r);
                            // The e-match selected concrete representatives
                            // from child classes. Rebuilding must connect the
                            // instantiated pattern to the matched class.
                            fp::require(closure_.equivalent(a,item.first),"e-match witness reconstruction failed");
                            if(closure_.equivalent(a,b))continue;
                            auto cert=eq.instantiate(theory_,context_,subst,reverse,budget_,policy_);
                            changed|=closure_.merge(cert);
                            if(stop&&closure_.equivalent(stop->first,stop->second))return report(SaturationStatus::GoalReached);
                        }
                    }
                }
                closure_.rebuild();auto after=closure_.stats();
                if(!changed&&after.terms==before.terms&&after.unions==before.unions){
                    return report(SaturationStatus::Saturated);
                }
            }
            return report(SaturationStatus::RoundLimit);
        }catch(const MatchLimit&){
            return report(SaturationStatus::MatchLimit);
        }catch(const fp::Error& e){
            if(e.status()!=fp::Status::ResourceLimit)throw;
            return report(SaturationStatus::ResourceLimit);
        }
    }
    Extraction extract(Id root,Cost local_cost={}){
        if(!local_cost)local_cost=[](const fp::Term&){return std::uint64_t(1);};
        auto idx=index();auto target=closure_.representative(root);
        struct Value{fp::Term term;std::uint64_t cost;};
        std::map<Id,Value> cheapest;
        std::map<Id,std::uint64_t> weights;
        for(const auto& item:idx)for(const auto& node:item.second){
            budget_.tick();
            auto cost=local_cost(closure_.term(node.witness));
            fp::require(cost>0,"e-graph costs must be positive");
            weights.emplace(node.witness,cost);
        }
        // Positive local costs make a minimum finite solution acyclic in
        // class dependencies even in the presence of recursive e-classes.
        for(std::size_t pass=0;pass<=idx.size();++pass){
            bool changed=false;
            for(const auto& [ec,nodes]:idx)for(const auto& node:nodes){
                budget_.tick();
                const auto& witness=closure_.term(node.witness);
                auto cost=weights.at(node.witness);
                std::vector<fp::Term> children;bool ready=true;
                for(auto child:node.key.children){
                    auto i=cheapest.find(child);
                    // An overflowing candidate cannot beat any representable total.
                    if(i==cheapest.end()||i->second.cost>std::numeric_limits<std::uint64_t>::max()-cost){
                        ready=false;break;
                    }
                    cost+=i->second.cost;children.push_back(i->second.term);
                }
                if(!ready)continue;
                auto i=cheapest.find(ec);
                if(i!=cheapest.end()&&cost>i->second.cost)continue;
                auto term=node.key.children.empty()?witness:fp::rebuild(witness,std::move(children));
                if(i==cheapest.end()||cost<i->second.cost||term<i->second.term){
                    cheapest.insert_or_assign(ec,Value{term,cost});changed=true;
                }
            }
            if(!changed)break;
            if(pass==idx.size())throw fp::Error("e-graph extraction did not settle",fp::Status::ResourceLimit);
        }
        auto best=cheapest.find(target);
        fp::bounded(best!=cheapest.end(),"e-graph extraction cost overflow");
        auto evidence=closure_.explain_without_inserting(root,best->second.term);
        fp::require(bool(evidence),"extracted expression lacks equality witness");
        return {best->second.term,best->second.cost,std::move(*evidence)};
    }
};

inline fp::Tactic tactic(SaturationLimits cap={}){
    return [cap](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        if(j.conclusion.op()!=fp::Op::Equal)return {};
        EGraph graph(t,j.assumptions,p,l,cap);fp::Budget budget(l);
        auto a=graph.add(j.conclusion.args()[0]),b=graph.add(j.conclusion.args()[1]);
        if(auto cert=graph.explain(a,b))return cert;
        for(const auto& input:j.assumptions){
            if(input.op()!=fp::Op::Forall)continue;
            auto body=input;
            while(body.op()==fp::Op::Forall)body=body.args()[0];
            if(body.op()!=fp::Op::Equal)continue;
            try{graph.add(Equation::assumption(t,input,j.assumptions,budget,p));}
            catch(const fp::Error& e){if(e.status()==fp::Status::ResourceLimit)throw;}
        }
        auto result=graph.saturate(std::make_pair(a,b));
        if(result.status==SaturationStatus::ResourceLimit)return {};
        return graph.explain(a,b);
    };
}
}
