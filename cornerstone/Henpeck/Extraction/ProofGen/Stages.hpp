#pragma once
#include "Pipeline.hpp"
namespace Henpeck::proofgen {
// A first-class host stage may propose any sequence of rewrites justified
// by an existing checked pass kind. Native callbacks are not proof rules;
// their output is checked without invoking the provider during replay.
using StageProvider=std::function<VerifiedArtifact(const Program&,const VerifiedLimits&)>;
struct Stage {
    std::string name;
    PassKind kind;
    StageProvider propose;
};
struct StageRequest {
    std::string name;
    std::size_t parent{};
};
inline bool operator==(const StageRequest& a,const StageRequest& b){
    return a.name==b.name&&a.parent==b.parent;
}
class StageRegistry {
    std::map<std::string,Stage,std::less<>> stages_;
public:
    void add(Stage s){
        require(keyword_valid(s.name)&&verified_detail::valid_pass(s.kind)&&bool(s.propose),"invalid stage registration");
        require(stages_.emplace(s.name,std::move(s)).second,"duplicate stage");
    }
    const Stage& find(std::string_view name)const{
        auto i=stages_.find(name);if(i==stages_.end())throw Error("unknown ProofGen stage");return i->second;
    }
    static StageRegistry standard(){
        StageRegistry r;
        for(auto [name,kind]:std::vector<std::pair<std::string,PassKind>>{
          {"scalars",PassKind::Scalars},{"products",PassKind::Products},{"control",PassKind::Control},
          {"substitution",PassKind::Substitution},{"datatypes",PassKind::Datatypes},{"recursion",PassKind::Recursion},{"inline",PassKind::Inline}}){
            r.add({name,kind,[pass=kind](const Program& p,const VerifiedLimits& l){return compile_verified_dag(p,{{pass,0}},l);}});
        }
        return r;
    }
    VerifiedArtifact compile(const Program& source,const std::vector<StageRequest>& plan,const VerifiedLimits& l={})const{
        verify(source,l.ir);bounded(plan.size()<=l.max_passes,"custom stage DAG limit");
        std::vector<PassPlan> schedule;
        schedule.reserve(plan.size());
        for(const auto& request:plan){
            require(keyword_valid(request.name),"invalid custom stage name");
            schedule.push_back({find(request.name).kind,request.parent});
        }
        Budget budget(l.ir);
        verified_detail::States states(schedule,budget,l);
        states.save(0,source);
        VerifiedArtifact out;out.input=source;out.output=source;
        for(std::size_t i=0;i<plan.size();++i){
            auto& stage=find(plan[i].name);auto parent=plan[i].parent;
            const auto input=states.get(parent);
            auto result=stage.propose(input,l);
            require(result.passes.size()==1&&result.passes.front().kind==stage.kind&&result.passes.front().parent==0,"stage provider must prove one admitted pass");
            auto begin=out.steps.size();bounded(result.steps.size()<=l.max_rewrites-begin,"custom stage rewrite limit");
            require(replay_verified(input,result,l),"stage provider returned invalid certificate");
            out.steps.insert(out.steps.end(),std::make_move_iterator(result.steps.begin()),std::make_move_iterator(result.steps.end()));
            out.passes.push_back({stage.kind,parent,begin,out.steps.size()});
            if(i+1==plan.size())out.output=std::move(result.output);
            else states.save(i+1,std::move(result.output));
        }
        require(replay_verified(source,out,l),"composed stage proof failed");return out;
    }
    bool replay(const Program& p,const std::vector<StageRequest>& requested,const VerifiedArtifact& a,const VerifiedLimits& l={})const{
        try{
            require(requested.size()==a.passes.size(),"stage count mismatch");
            for(std::size_t i=0;i<requested.size();++i)
                require(find(requested[i].name).kind==a.passes[i].kind&&requested[i].parent==a.passes[i].parent,"stage plan mismatch");
            return replay_verified(p,a,l);
        }catch(const std::exception&){return false;}
    }
};
struct StagedCompilation {
    std::vector<StageRequest> plan;
    Compilation compilation;
};
inline StagedCompilation compile_stages(const Program& p,const std::vector<StageRequest>& plan,const StageRegistry& stages,
                                       std::string_view target,const TargetRegistry& registry,Limits l={}){
    auto v=stages.compile(p,plan,compiler_limits(l));auto a=registry.emit(v.output,target,l);
    return {plan,{std::move(v),std::move(a)}};
}
inline bool replay_stages(const Program& p,const StagedCompilation& a,const StageRegistry& stages,const TargetRegistry& registry,Limits l={}){
    return stages.replay(p,a.plan,a.compilation.verified,compiler_limits(l))&&registry.replay(a.compilation.verified.output,a.compilation.target,l);
}
inline bool replay_stages(const Program& p,const StagedCompilation& a,const std::vector<StageRequest>& expected,
                          std::string_view target,const StageRegistry& stages,const TargetRegistry& registry,Limits l={}){
    return a.plan==expected&&a.compilation.target.target==target&&replay_stages(p,a,stages,registry,l);
}
inline std::string serialize_stages(const StagedCompilation& a,Limits l={}){
    wire_detail::Writer w("HPST1;",l);
    bounded(a.plan.size()<=compiler_limits(l).max_passes,"stage plan size limit");
    w.count(a.plan.size());
    for(std::size_t i=0;i<a.plan.size();++i){
        const auto& request=a.plan[i];
        require(keyword_valid(request.name)&&request.parent<=i,"invalid custom stage plan");
        w.field(request.name);w.count(request.parent);
    }
    w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline StagedCompilation load_stages(std::string_view text,const Program& p,const StageRegistry& stages,
                                    const TargetRegistry& registry,Limits l={}){
    wire_detail::Reader r(text,"HPST1;",l);auto n=r.count(compiler_limits(l).max_passes);std::vector<StageRequest> plan;
    for(std::size_t i=0;i<n;++i)plan.push_back({r.field(),r.count(i)});
    auto c=deserialize_compilation(r.field(),l);r.end();StagedCompilation a{std::move(plan),std::move(c)};
    require(replay_stages(p,a,stages,registry,l)&&serialize_stages(a,l)==text,"stage pipeline replay failed");return a;
}
}
