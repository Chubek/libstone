#pragma once
#include <libproof/LibProof.hpp>
#include <deque>
#include <tuple>

namespace henpeck::algorithms::congruence {
namespace fp = Firestone::proof;
using Id = std::size_t;

// The search arena contains candidate inference nodes, never theorem handles.
// A result is compacted and independently replayed in the original theory.
class ProofArena {
    friend class Closure;
    const fp::Theory& theory_;
    fp::Budget& budget_;
    fp::Policy policy_;
    std::vector<fp::ProofNode> nodes_;
    // Explanation nodes are temporary; the compacted certificate owns its DAG.
    class Scratch {
        std::vector<fp::ProofNode>& nodes_;
        std::size_t start_;
    public:
        explicit Scratch(ProofArena& arena):nodes_(arena.nodes_),start_(nodes_.size()){}
        Scratch(const Scratch&)=delete;
        Scratch& operator=(const Scratch&)=delete;
        ~Scratch(){while(nodes_.size()>start_)nodes_.pop_back();}
    };
public:
    ProofArena(const fp::Theory& theory, fp::Budget& budget, fp::Policy policy={})
        : theory_(theory),budget_(budget),policy_(std::move(policy)) {}
    fp::ProofId add(fp::ProofNode node) {
        budget_.tick();
        fp::bounded(nodes_.size()<budget_.limits().nodes,"equality proof node limit");
        for(auto id:node.premises)fp::require(id<nodes_.size(),"forward equality proof edge");
        nodes_.push_back(std::move(node));return nodes_.size()-1;
    }
    fp::ProofId import(const fp::Certificate& cert,const fp::Context& allowed){
        fp::require(std::includes(allowed.begin(),allowed.end(),cert.claim.assumptions.begin(),cert.claim.assumptions.end()),"equality certificate assumptions escape");
        auto checked=fp::Kernel().check(theory_,cert,policy_,budget_.limits());
        if(!checked)throw fp::Error(checked.diagnostic.message,checked.diagnostic.status);
        budget_.tick(checked.steps);
        auto offset=nodes_.size();
        for(auto n:cert.nodes){for(auto& i:n.premises)i+=offset;add(std::move(n));}
        return offset+cert.root;
    }
    fp::Certificate finish(fp::ProofId proof,const fp::Judgment& judgment){
        auto root=add({fp::Rule::Weaken,{proof},std::vector<fp::Term>(judgment.assumptions.begin(),judgment.assumptions.end())});
        auto result=fp::compact_certificate(theory_,nodes_,root,judgment,budget_.limits());
        auto checked=fp::Kernel().check(theory_,result,policy_,budget_.limits());
        if(!checked)throw fp::Error(checked.diagnostic.message,checked.diagnostic.status);
        budget_.tick(checked.steps);
        return result;
    }
};

// Exact typed ground congruence: free variables are *rigid* symbols and
// binders are opaque leaves. No unification or beta/delta conversion is
// assumed. Explicit equality merges are certified; congruence merges carry
// proofs of their children. Union-find is independent of the proof forest.
class Closure {
    struct Signature {
        fp::Op op; fp::Type type; std::vector<Id> children;
        friend bool operator<(const Signature& a,const Signature& b){
            return std::tie(a.op,a.type,a.children)<std::tie(b.op,b.type,b.children);
        }
    };
    struct Edge { Id to; fp::ProofId proof; bool reverse; };
    struct Node {
        fp::Term term;
        std::vector<Id> children;
        Id parent; std::size_t rank=0;
        std::set<Id> uses;
        std::vector<Edge> edges;
        std::optional<Signature> signature;
    };
    const fp::Theory theory_;
    const fp::Context context_;
    const fp::Policy policy_;
    fp::Budget budget_;
    ProofArena proofs_;
    std::vector<Node> nodes_;
    std::map<fp::Term,Id> ids_;
    std::map<Signature,std::set<Id>> buckets_;
    std::set<Id> dirty_;
    std::size_t unions_=0,signatures_=0;
    Id find(Id i){
        budget_.tick();fp::require(i<nodes_.size(),"unknown congruence node");
        auto r=i;
        while(nodes_[r].parent!=r){budget_.tick();r=nodes_[r].parent;}
        while(nodes_[i].parent!=i){auto next=nodes_[i].parent;nodes_[i].parent=r;i=next;}
        return r;
    }
    Signature signature(Id id){
        const auto& n=nodes_[id];std::vector<Id> children;
        for(auto c:n.children)children.push_back(find(c));
        return {n.term.op(),n.term.type(),std::move(children)};
    }
    bool same_signature(const Signature& a,const Signature& b)const{return !(a<b)&&!(b<a);}
    Id insert(const fp::Term& t){
        budget_.tick();auto existing=ids_.find(t);if(existing!=ids_.end())return existing->second;
        std::vector<Id> children;
        if(!fp::is_binder(t.op()))for(const auto& child:t.args())children.push_back(insert(child));
        fp::bounded(nodes_.size()<budget_.limits().nodes,"congruence term limit");
        auto id=nodes_.size();nodes_.push_back({t,children,id,0,{},{},{}});
        ids_.emplace(t,id);
        for(auto child:children)nodes_[find(child)].uses.insert(id);
        if(!children.empty())dirty_.insert(id);
        return id;
    }
    fp::ProofId path(Id a,Id b){
        fp::require(find(a)==find(b),"no congruence explanation");
        if(a==b)return proofs_.add({fp::Rule::Refl,{}, {nodes_[a].term}});
        std::map<Id,std::pair<Id,Edge>> previous;
        std::set<Id> seen{a};std::deque<Id> queue{a};
        while(!queue.empty()&&!seen.count(b)){
            auto current=queue.front();queue.pop_front();budget_.tick();
            for(auto edge:nodes_[current].edges){
                budget_.tick();if(!seen.insert(edge.to).second)continue;
                previous.emplace(edge.to,std::make_pair(current,edge));
                queue.push_back(edge.to);
            }
        }
        fp::require(seen.count(b)!=0,"missing congruence proof forest path");
        std::vector<Edge> chain;
        for(auto cur=b;cur!=a;){const auto& step=previous.at(cur);chain.push_back(step.second);cur=step.first;}
        std::optional<fp::ProofId> root;
        for(auto i=chain.rbegin();i!=chain.rend();++i){
            auto p=i->reverse?proofs_.add({fp::Rule::Sym,{i->proof}}):i->proof;
            root=root?proofs_.add({fp::Rule::Trans,{*root,p}}):p;
        }
        return *root;
    }
    bool unite(Id a,Id b,fp::ProofId proof){
        fp::require(nodes_[a].term.type()==nodes_[b].term.type(),"cross-type congruence merge");
        auto u=find(a),v=find(b);if(u==v)return false;
        nodes_[a].edges.push_back({b,proof,false});nodes_[b].edges.push_back({a,proof,true});
        if(nodes_[u].rank<nodes_[v].rank)std::swap(u,v);
        if(nodes_[u].rank==nodes_[v].rank)++nodes_[u].rank;
        nodes_[v].parent=u;
        // Only parents of the losing representative change signatures.
        for(auto p:nodes_[v].uses){budget_.tick();dirty_.insert(p);nodes_[u].uses.insert(p);}
        nodes_[v].uses.clear();++unions_;return true;
    }
    struct Witness {Id id;std::optional<fp::ProofId> proof;};
    using Witnesses=std::map<fp::Term,Witness>;

    fp::ProofId connect(Id from,const Witness& witness){
        if(witness.proof&&from==witness.id)return *witness.proof;
        auto p=path(from,witness.id);
        return witness.proof?proofs_.add({fp::Rule::Trans,{p,*witness.proof}}):p;
    }

    // With signatures rebuilt, prove witness = target from the bottom up.
    // An exact witness needs no extra proof until used as a premise.
    std::optional<Witness> reconstruct(const fp::Term& target,Witnesses& memo,std::size_t depth){
        budget_.tick();budget_.depth(depth);
        auto cached=memo.find(target);
        if(cached!=memo.end())return cached->second;
        auto exact=ids_.find(target);
        if(exact!=ids_.end())return Witness{exact->second,{}};
        if(target.args().empty()||fp::is_binder(target.op()))return {};
        Signature key{target.op(),target.type(),{}};
        std::vector<Witness> children;
        for(const auto& child:target.args()){
            auto witness=reconstruct(child,memo,depth+1);
            if(!witness)return {};
            key.children.push_back(find(witness->id));
            children.push_back(*witness);
        }
        auto bucket=buckets_.find(key);
        if(bucket==buckets_.end())return {};
        auto id=*bucket->second.begin();
        std::vector<fp::ProofId> premises;
        for(std::size_t i=0;i<children.size();++i)
            premises.push_back(connect(nodes_[id].children[i],children[i]));
        auto proof=proofs_.add({fp::Rule::Congruence,std::move(premises),{nodes_[id].term,target}});
        return memo.emplace(target,Witness{id,proof}).first->second;
    }
public:
    struct Stats {std::size_t terms,unions,signatures,steps;};
    explicit Closure(fp::Theory theory,fp::Context context={},fp::Policy policy={},fp::Limits limits={})
        :theory_(std::move(theory)),context_(std::move(context)),policy_(std::move(policy)),budget_(limits),proofs_(theory_,budget_,policy_){
        for(const auto& input:context_){
            theory_.proposition(input,budget_);
            if(input.op()!=fp::Op::Equal)continue;
            auto a=insert(input.args()[0]),b=insert(input.args()[1]);
            if(find(a)!=find(b))unite(a,b,proofs_.add({fp::Rule::Assume,{}, {input}}));
        }
    }
    Closure(const Closure&)=delete;Closure& operator=(const Closure&)=delete;
    Id add(const fp::Term& t){theory_.validate(t,budget_);return insert(t);}
    const fp::Term& term(Id id)const{return nodes_.at(id).term;}
    const std::vector<Id>& children(Id id)const{return nodes_.at(id).children;}
    std::size_t size()const{return nodes_.size();}
    bool contains(const fp::Term& t)const{return ids_.count(t)!=0;}
    Id representative(Id id){return find(id);}
    bool merge(const fp::Certificate& cert){
        fp::require(cert.claim.conclusion.op()==fp::Op::Equal,"not an equality certificate");
        auto p=proofs_.import(cert,context_);
        auto a=add(cert.claim.conclusion.args()[0]),b=add(cert.claim.conclusion.args()[1]);
        return unite(a,b,p);
    }
    void rebuild(){
        while(!dirty_.empty()){
            budget_.tick();auto id=*dirty_.begin();dirty_.erase(dirty_.begin());
            auto& n=nodes_[id];if(n.signature){
                auto i=buckets_.find(*n.signature);
                if(i!=buckets_.end()){i->second.erase(id);if(i->second.empty())buckets_.erase(i);}
            }
            auto s=signature(id);++signatures_;
            auto& bucket=buckets_[s];
            std::optional<Id> collision;
            for(auto other:bucket){
                budget_.tick();
                if(find(id)!=find(other)&&same_signature(s,signature(other))){collision=other;break;}
            }
            bucket.insert(id);n.signature=s;
            if(collision){
                std::vector<fp::ProofId> premises;
                for(std::size_t i=0;i<n.children.size();++i)premises.push_back(path(n.children[i],nodes_[*collision].children[i]));
                auto p=proofs_.add({fp::Rule::Congruence,std::move(premises),{n.term,nodes_[*collision].term}});
                unite(id,*collision,p);
                // A bucket can contain multiple classes due to stale entries;
                // reconsider until all current collisions are accounted for.
                dirty_.insert(id);
            }
        }
    }
    bool equivalent(Id a,Id b){rebuild();return find(a)==find(b);}
    bool equivalent(const fp::Term& a,const fp::Term& b){
        auto l=add(a),r=add(b);return equivalent(l,r);
    }
    std::optional<fp::Certificate> explain(Id a,Id b){
        if(!equivalent(a,b))return {};
        ProofArena::Scratch scratch(proofs_);
        auto p=path(a,b);return proofs_.finish(p,{context_,fp::equal(nodes_[a].term,nodes_[b].term)});
    }
    std::optional<fp::Certificate> explain_without_inserting(Id from,const fp::Term& target){
        theory_.validate(target,budget_);
        rebuild();
        auto source=find(from);
        ProofArena::Scratch scratch(proofs_);
        Witnesses memo;
        auto witness=reconstruct(target,memo,1);
        if(!witness||source!=find(witness->id))return {};
        return proofs_.finish(connect(from,*witness),{context_,fp::equal(nodes_[from].term,target)});
    }
    std::optional<fp::Certificate> explain(const fp::Term& a,const fp::Term& b){
        auto l=add(a),r=add(b);return explain(l,r);
    }
    Stats stats()const{return {nodes_.size(),unions_,signatures_,budget_.used()};}
};

inline fp::Tactic tactic(){
    return [](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,fp::Limits l)->std::optional<fp::Certificate>{
        fp::Budget b(l);t.validate(j,b);
        Closure c(t,j.assumptions,p,l);
        if(j.conclusion.op()==fp::Op::Equal)return c.explain(j.conclusion.args()[0],j.conclusion.args()[1]);
        for(const auto& a:j.assumptions){
            if(auto eq=c.explain(a,j.conclusion)){
                fp::Budget budget(l);ProofArena arena(t,budget,p);
                auto ep=arena.import(*eq,j.assumptions),ap=arena.add({fp::Rule::Assume,{}, {a}});
                return arena.finish(arena.add({fp::Rule::EqMp,{ep,ap}}),j);
            }
        }
        return {};
    };
}
}
