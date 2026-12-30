#pragma once
#include "../../Extraction/ProofGen/ConstructivePipeline.hpp"
#include "../../Extraction/ProofGen/Stages.hpp"
#include "../../Extraction/ProofGen/Arguments.hpp"
#include "../../Extraction/ProofGen/Extensions.hpp"
namespace Henpeck::proofgen {
// Embedders may extend target selection using the same registry. In-process
// native callbacks are trusted host code, not proof-producing authorities.
class ProofGen {
    TargetRegistry targets_=standard_targets();
    StageRegistry stages_=StageRegistry::standard();
public:
    TargetRegistry& targets() noexcept{return targets_;}
    const TargetRegistry& targets()const noexcept{return targets_;}
    StageRegistry& stages() noexcept{return stages_;}
    const StageRegistry& stages()const noexcept{return stages_;}
    void add_profile(Profile p){targets_.add_declarative(std::move(p));}
    ConstructivePipeline extract(std::string_view proof,std::string_view target,Limits l={})const{return constructive_pipeline(proof,target,targets_,l);}
    GeneralPipeline synthesize(const synthesis_detail::g::Plan& plan,const synthesis_detail::g::Problem& problem,
                               const SynthesisCost& cost,std::string_view target,Limits l={})const{
        return general_pipeline(plan,problem,cost,target,targets_,l);
    }
    InductivePipeline synthesize(const inductive_synthesis_detail::s::Plan& plan,const inductive_synthesis_detail::s::Problem& problem,
                                 std::string_view target,Limits l={})const{return inductive_pipeline(plan,problem,target,targets_,l);}
    EquationPipeline equation(const Firestone::proof::Theory& theory,const HOLEquation& eq,std::string_view certificate,
                              std::string_view target,Limits l={})const{return equation_pipeline(theory,eq,certificate,target,targets_,l);}
    Compilation compile(const Program& source,std::string_view target,Limits l={})const{return compile_to(source,target,targets_,l);}
    StagedCompilation compile(const Program& source,const std::vector<StageRequest>& plan,std::string_view target,Limits l={})const{
        return compile_stages(source,plan,stages_,target,targets_,l);
    }
    // This self-contained path uses the portable builtin/declarative targets.
    // For native extensions, lower_language() and the checked compile() APIs
    // expose the typed computation without embedding callbacks in the bundle.
    PipelineArtifact language(std::string_view source,std::string_view target,std::string_view profile={},Limits l={})const{
        return language_pipeline(source,target,profile,l);
    }
    bool replay(const Program& source,const Compilation& a,Limits l={})const{return replay_compilation(source,a,targets_,l);}
};
}
