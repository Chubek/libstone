#pragma once
#include "Constructive.hpp"
#include "../../Algorithms/Synthesis/InductiveSearch.hpp"

namespace Henpeck::proofgen {
namespace inductive_synthesis_detail {
namespace p=Firestone::proof;
namespace s=henpeck::algorithms::synthesis::inductive;
inline std::string plan_wire(const s::Plan& plan,p::Limits limits) {
    std::string out="HIP1;";
    p::field(out,plan.signature().key());
    p::wire::num(out,plan.height());
    p::field(out,plan.grammar().start);
    p::wire::num(out,plan.grammar().categories.size());
    for(const auto& cat:plan.grammar().categories) {
        p::field(out,cat.name);p::field(out,cat.type.key());p::wire::num(out,cat.rules.size());
        for(const auto& rule:cat.rules) {
            p::field(out,rule.function.key());p::wire::num(out,rule.children.size());
            for(const auto& name:rule.children)p::field(out,name);
            p::wire::check_size(out,limits);
        }
        p::wire::check_size(out,limits);
    }
    p::wire::check_size(out,limits);return out;
}
inline std::string problem_wire(const s::Problem& problem,p::Limits limits) {
    std::string out="HIQ1;";
    p::field(out,problem.type.key());p::wire::num(out,problem.examples.size());
    for(const auto& ex:problem.examples) {
        p::wire::num(out,ex.arguments.size());
        for(const auto& arg:ex.arguments)p::field(out,arg.key());
        p::field(out,ex.result_type.key());p::field(out,ex.expected.key());
        p::wire::check_size(out,limits);
    }
    p::wire::check_size(out,limits);return out;
}
inline ConstructiveArtifact checked_extract(const s::Plan& plan,const s::Problem& problem,std::string_view evidence,p::Limits limits) {
    auto diagnostic=s::replay(plan,problem,s::Evidence{std::string(evidence)},limits);
    if(diagnostic.status!=p::Status::Checked)throw p::Error(diagnostic.message,diagnostic.status);
    // FHI1 checks the exact candidate type and all exact input/output examples;
    // constructive extraction subsequently checks the same proof itself.
    return extract_constructive(evidence,limits);
}
}
struct InductiveSynthesisArtifact {
    std::string plan,problem,evidence;
    ConstructiveArtifact extraction;
};
struct InductiveSynthesisOutcome {
    Firestone::proof::Diagnostic diagnostic;
    std::optional<InductiveSynthesisArtifact> artifact;
};
inline InductiveSynthesisOutcome synthesize_inductive(const inductive_synthesis_detail::s::Plan& plan,
                                                      const inductive_synthesis_detail::s::Problem& problem,
                                                      Limits limits={}) {
    namespace s=inductive_synthesis_detail::s;
    try {
        auto result=s::solve(plan,problem,limits);
        if(!result.evidence)return {result.diagnostic,{}};
        auto extraction=inductive_synthesis_detail::checked_extract(plan,problem,result.evidence->candidate,limits);
        return {{Status::Checked,"constructive candidate checked and extracted",{}},
                InductiveSynthesisArtifact{inductive_synthesis_detail::plan_wire(plan,limits),
                    inductive_synthesis_detail::problem_wire(problem,limits),result.evidence->candidate,std::move(extraction)}};
    } catch(const Error& e){return {{e.status(),e.what(),{}},{}};}
      catch(const std::bad_alloc&){return {{Status::ResourceLimit,"allocation failure",{}},{}};}
}
inline bool replay_inductive_synthesis(const inductive_synthesis_detail::s::Plan& plan,
                                      const inductive_synthesis_detail::s::Problem& problem,
                                      const InductiveSynthesisArtifact& artifact,Limits limits={}) {
    try {
        if(artifact.plan!=inductive_synthesis_detail::plan_wire(plan,limits)||
           artifact.problem!=inductive_synthesis_detail::problem_wire(problem,limits)||
           artifact.evidence!=artifact.extraction.certificate)return false;
        auto extracted=inductive_synthesis_detail::checked_extract(plan,problem,artifact.evidence,limits);
        return extracted.program==artifact.extraction.program&&replay_constructive(artifact.extraction,limits);
    } catch(const Error&){return false;}
      catch(const std::bad_alloc&){return false;}
}
inline std::string serialize_inductive_synthesis(const InductiveSynthesisArtifact& artifact,Limits limits={}) {
    namespace p=Firestone::proof;
    std::string out="HPI1;";
    p::wire::check_size(out,limits);
    for(const auto* field:{&artifact.plan,&artifact.problem,&artifact.evidence}) {
        p::bounded(field->size()<=limits.bytes-out.size(),"inductive bundle byte limit");
        p::field(out,*field);p::wire::check_size(out,limits);
    }
    return out;
}
inline InductiveSynthesisArtifact load_inductive_synthesis(std::string_view wire,
                                    const inductive_synthesis_detail::s::Plan& plan,
                                    const inductive_synthesis_detail::s::Problem& problem,Limits limits={}) {
    namespace p=Firestone::proof;
    p::require(wire.substr(0,5)=="HPI1;","invalid inductive synthesis bundle");
    p::Budget b(limits);p::wire::Reader reader(wire.substr(5),b);
    auto plan_text=reader.str(),problem_text=reader.str(),evidence=reader.str();reader.end();
    p::require(plan_text==inductive_synthesis_detail::plan_wire(plan,limits)&&
               problem_text==inductive_synthesis_detail::problem_wire(problem,limits),"inductive plan/problem mismatch");
    auto extraction=inductive_synthesis_detail::checked_extract(plan,problem,evidence,limits);
    InductiveSynthesisArtifact out{std::move(plan_text),std::move(problem_text),std::move(evidence),std::move(extraction)};
    p::require(serialize_inductive_synthesis(out,limits)==wire,"noncanonical inductive bundle");return out;
}
}
