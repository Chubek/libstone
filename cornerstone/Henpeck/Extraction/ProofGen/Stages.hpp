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
            r.add({name,kind,[kind](const Program& p,const VerifiedLimits& l){return compile_verified_dag(p,{{kind,0}},l);}});
        }
        return r;
    }
    VerifiedArtifact compile(const Program& source,const std::vector<StageRequest>& plan,const VerifiedLimits& l={})const{
        verify(source,l.ir);bounded(plan.size()<=l.max_passes,"custom stage DAG limit");
        VerifiedArtifact out;out.input=source;out.output=source;
        std::vector<Program> snapshots{source};std::size_t stored=serialize(source,l.ir).size();
        bounded(stored<=l.max_snapshot_bytes,"custom stage snapshots limit");
        for(std::size_t i=0;i<plan.size();++i){
            auto& stage=find(plan[i].name);auto parent=plan[i].parent;
            require(parent<=i&&parent<snapshots.size(),"invalid custom stage parent");
            const auto& input=snapshots[parent];auto result=stage.propose(input,l);
            require(result.passes.size()==1&&result.passes.front().kind==stage.kind&&result.passes.front().parent==0,"stage provider must prove one admitted pass");
            require(replay_verified(input,result,l),"stage provider returned invalid certificate");
            auto begin=out.steps.size();bounded(result.steps.size()<=l.max_rewrites-begin,"custom stage rewrite limit");
            out.steps.insert(out.steps.end(),result.steps.begin(),result.steps.end());
            out.passes.push_back({stage.kind,parent,begin,out.steps.size()});
            auto bytes=serialize(result.output,l.ir).size();bounded(bytes<=l.max_snapshot_bytes-stored,"custom stage snapshots limit");stored+=bytes;
            snapshots.push_back(std::move(result.output));
        }
        out.output=std::move(snapshots.back());require(replay_verified(source,out,l),"composed stage proof failed");return out;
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
inline std::string serialize_stages(const StagedCompilation& a,Limits l={}){
    wire_detail::Writer w("HPST1;",l);
    bounded(a.plan.size()<=compiler_limits(l).max_passes,"stage plan size limit");
    w.count(a.plan.size());for(auto& n:a.plan){w.field(n.name);w.count(n.parent);}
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
