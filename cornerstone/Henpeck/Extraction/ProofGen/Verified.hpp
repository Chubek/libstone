#pragma once
#include "Rewrite.hpp"

namespace Henpeck::proofgen {
struct VerifiedLimits {
    Limits ir{};
    std::size_t max_rewrites=4096, max_passes=64, max_rounds=4, max_unfold=32;
    std::size_t max_snapshot_bytes=16*1024*1024;
};
struct RewriteStep {
    std::size_t function{};
    std::vector<std::size_t> path{};
    RewriteRule rule{};
};
struct PassRecord {
    PassKind kind{};
    std::size_t parent{},begin{},end{}; // parent 0 is source; pass i is node i+1
};
struct PassPlan { PassKind kind{}; std::size_t parent{}; };
struct VerifiedArtifact {
    Program input,output;
    std::vector<RewriteStep> steps;
    std::vector<PassRecord> passes;
};
inline std::vector<PassKind> default_verified_pipeline(){
    return {PassKind::Scalars,PassKind::Products,PassKind::Control,PassKind::Substitution,
            PassKind::Datatypes,PassKind::Recursion};
}
namespace verified_detail {
inline const std::vector<RewriteRule>& rules(){
    static const std::vector<RewriteRule> rs={RewriteRule::Constant,RewriteRule::Projection,
        RewriteRule::Conditional,RewriteRule::EqualBranches,RewriteRule::Let,RewriteRule::Beta,
        RewriteRule::Identity,RewriteRule::Match,RewriteRule::Fold,RewriteRule::NatZero,
        RewriteRule::NatSuccessor,RewriteRule::Inline};return rs;
}
inline bool valid_pass(PassKind p){return p>=PassKind::Scalars&&p<=PassKind::Inline;}
inline Expr& at(Program& p,const RewriteStep& step,const VerifiedLimits& limits){
    require(step.function<p.functions.size(),"certificate function out of range");
    bounded(step.path.size()<=limits.ir.depth,"certificate path depth exceeded");
    Expr* sub=&p.functions[step.function].body;
    for(auto i:step.path){require(i<sub->kids.size(),"certificate path out of range");sub=&sub->kids[i];}
    return *sub;
}
inline void checked_program(const Program& p,Budget& b){
    rewrite_detail::CopyBudget copies(b);
    for(auto& f:p.functions)copies.tree(f.body);
    // Serializer also verifies the whole typed program, including call DAG,
    // type signatures, and canonical value/type encodings.
    (void)serialize(p,b.limits());
}
struct Chosen { RewriteStep step; Expr replacement; };
inline std::optional<Chosen> find(const Program& p,const Expr& e,std::size_t f,
        std::vector<std::size_t>& path,PassKind pass,Budget& b,const VerifiedLimits& limits){
    b.tick();b.depth(path.size());
    for(std::size_t i=0;i<e.kids.size();++i){
        path.push_back(i);auto r=find(p,e.kids[i],f,path,pass,b,limits);path.pop_back();if(r)return r;
    }
    for(auto rule:rules())if(permits(pass,rule)){
        auto replacement=rewrite_detail::derive(p,e,rule,b,limits.max_unfold);
        if(replacement&&*replacement!=e)return Chosen{{f,path,rule},std::move(*replacement)};
    }
    return {};
}
inline void limits_for(const VerifiedArtifact& a,const VerifiedLimits& l){
    bounded(a.steps.size()<=l.max_rewrites&&a.passes.size()<=l.max_passes,"certificate length limit");
}
// An explicit branching DAG may retain earlier states. Retain only nodes
// that still have consumers, and charge their canonical serialized size.
// A stage has one semantic parent; different branches never silently merge.
class States {
    std::vector<std::size_t> uses_,sizes_;
    std::vector<std::optional<Program>> states_;
    std::size_t bytes_{};
    Budget& budget_;
    const VerifiedLimits& limits_;
public:
    States(const std::vector<PassPlan>& plans,Budget& b,const VerifiedLimits& l):
        uses_(plans.size()+1),sizes_(plans.size()+1),states_(plans.size()+1),budget_(b),limits_(l){
        for(std::size_t i=0;i<plans.size();++i){
            require(valid_pass(plans[i].kind)&&plans[i].parent<=i,"non-topological pass DAG");
            ++uses_[plans[i].parent];
        }
    }
    void save(std::size_t node,Program p){
        if(!uses_[node])return;
        auto size=serialize(p,budget_.limits()).size();
        bounded(size<=limits_.max_snapshot_bytes-bytes_,"pass snapshot byte limit");
        sizes_[node]=size;bytes_+=size;states_[node]=std::move(p);
    }
    Program get(std::size_t node){
        require(uses_[node]&&states_[node].has_value(),"missing pass parent");
        if(--uses_[node]){checked_program(*states_[node],budget_);return *states_[node];}
        Program p=std::move(*states_[node]);states_[node].reset();bytes_-=sizes_[node];return p;
    }
};
inline void run_pass(VerifiedArtifact& a,PassKind pass,std::size_t parent,Budget& b,const VerifiedLimits& l){
    bounded(a.passes.size()<l.max_passes,"verified pass budget exhausted");
    PassRecord r{pass,parent,a.steps.size(),a.steps.size()};
    for(;;){
        std::optional<Chosen> chosen;
        for(std::size_t i=0;i<a.output.functions.size()&&!chosen;++i){
            std::vector<std::size_t> path;
            chosen=find(a.output,a.output.functions[i].body,i,path,pass,b,l);
        }
        if(!chosen)break;
        bounded(a.steps.size()<l.max_rewrites,"verified rewrite budget exhausted");
        at(a.output,chosen->step,l)=std::move(chosen->replacement);
        checked_program(a.output,b);
        a.steps.push_back(std::move(chosen->step));
    }
    r.end=a.steps.size();a.passes.push_back(r);
}
}
// Composer/scheduler is untrusted: the independently replayable artifact
// records each local path and rule, then the exact resulting checked program.
inline VerifiedArtifact compile_verified(const Program& input,const VerifiedLimits& l={},
        const std::vector<PassKind>& pipeline=default_verified_pipeline()){
    Budget b(l.ir);verified_detail::checked_program(input,b);
    bounded(pipeline.size()<=l.max_passes,"verified pipeline too long");
    for(auto p:pipeline)require(verified_detail::valid_pass(p),"invalid pipeline pass");
    VerifiedArtifact a;a.input=input;a.output=input;
    for(std::size_t round=0;round<l.max_rounds;++round){
        const auto previous=a.steps.size();
        for(auto pass:pipeline)
            verified_detail::run_pass(a,pass,a.passes.size(),b,l);
        if(a.steps.size()==previous||pipeline.empty())break;
    }
    return a;
}
// Explicitly branched schedules allow experimentation with several verified
// optimization alternatives. The last stage is the selected output node.
inline VerifiedArtifact compile_verified_dag(const Program& input,const std::vector<PassPlan>& plans,
                                              const VerifiedLimits& l={}){
    bounded(plans.size()<=l.max_passes,"verified pass DAG limit");
    Budget b(l.ir);verified_detail::checked_program(input,b);
    VerifiedArtifact a;a.input=input;a.output=input;
    verified_detail::States states(plans,b,l);states.save(0,input);
    for(std::size_t i=0;i<plans.size();++i){
        a.output=states.get(plans[i].parent);
        verified_detail::run_pass(a,plans[i].kind,plans[i].parent,b,l);
        if(i+1<plans.size())states.save(i+1,std::move(a.output));
    }
    return a;
}
// A proof's identity is pinned by the caller's expected input, not by the
// untrusted embedded source. The checker knows no optimizer strategy.
inline bool replay_verified(const Program& expected,const VerifiedArtifact& a,const VerifiedLimits& l={}){
    try{
        Budget b(l.ir);verified_detail::limits_for(a,l);
        verified_detail::checked_program(expected,b);
        verified_detail::checked_program(a.input,b);
        verified_detail::checked_program(a.output,b);
        require(expected==a.input,"certificate source mismatch");
        auto p=expected;std::size_t consumed=0;
        std::vector<PassPlan> plans;bool branching=false;
        for(std::size_t i=0;i<a.passes.size();++i){
            auto& pass=a.passes[i];plans.push_back({pass.kind,pass.parent});branching|=pass.parent!=i;
        }
        std::optional<verified_detail::States> states;
        if(branching){states.emplace(plans,b,l);states->save(0,expected);}
        for(std::size_t i=0;i<a.passes.size();++i){
            if(states)p=states->get(a.passes[i].parent);
            b.tick();const auto& pass=a.passes[i];
            require(verified_detail::valid_pass(pass.kind)&&pass.parent<=i&&pass.begin==consumed&&
                    pass.end>=pass.begin&&pass.end<=a.steps.size(),"malformed pass DAG");
            for(;consumed<pass.end;++consumed){
                auto& s=a.steps[consumed];
                require(permits(pass.kind,s.rule),"rewrite not admitted in claimed pass");
                auto& old=verified_detail::at(p,s,l);
                auto replacement=rewrite_detail::derive(p,old,s.rule,b,l.max_unfold);
                require(replacement.has_value()&&*replacement!=old,"local rewrite proof rejected");
                old=std::move(*replacement);
                verified_detail::checked_program(p,b);
            }
            if(states&&i+1<a.passes.size())states->save(i+1,std::move(p));
        }
        require(consumed==a.steps.size(),"unclaimed rewrite steps");
        return p==a.output;
    }catch(const std::exception&){return false;}
}
}

#include "VerifiedWire.hpp"
