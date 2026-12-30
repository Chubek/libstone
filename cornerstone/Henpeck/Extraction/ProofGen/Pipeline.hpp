#pragma once
#include "Constructive.hpp"
#include "Synthesis.hpp"
#include "InductiveSynthesis.hpp"
#include "HOLEquations.hpp"
#include "VerifiedWire.hpp"
#include "VerifiedExample.hpp"
#include "Targets.hpp"
#include "LanguageSource.hpp"
namespace Henpeck::proofgen {
struct Compilation {
    VerifiedArtifact verified;
    TargetArtifact target;
};
inline VerifiedLimits compiler_limits(Limits limits={}){VerifiedLimits result;result.ir=limits;return result;}
inline Compilation compile_to(const Program& p,std::string_view target,const TargetRegistry& registry,
                              Limits l={},const std::vector<PassKind>& passes=default_verified_pipeline()){
    verify(p,l);auto v=compile_verified(p,compiler_limits(l),passes);
    require(replay_verified(p,v,compiler_limits(l)),"compiler transformation replay failed");
    auto a=registry.emit(v.output,target,l);
    return {std::move(v),std::move(a)};
}
inline Compilation compile_to_dag(const Program& p,std::string_view target,const TargetRegistry& registry,
                                      const std::vector<PassPlan>& plans,Limits l={}){
    verify(p,l);auto v=compile_verified_dag(p,plans,compiler_limits(l));
    require(replay_verified(p,v,compiler_limits(l)),"compiler DAG replay failed");
    auto a=registry.emit(v.output,target,l);return {std::move(v),std::move(a)};
}
inline std::vector<PassPlan> parse_pass_plan(std::string_view text,Limits limits={}){
    bounded(text.size()<=limits.bytes&&text.size()<=65536,"pass-plan byte limit");
    static const std::map<std::string,PassKind> names{{"scalars",PassKind::Scalars},{"products",PassKind::Products},
       {"control",PassKind::Control},{"substitution",PassKind::Substitution},{"datatypes",PassKind::Datatypes},
       {"recursion",PassKind::Recursion},{"inline",PassKind::Inline}};
    std::vector<PassPlan> result;std::istringstream input{std::string(text)};std::string line;
    input.imbue(std::locale::classic());
    while(std::getline(input,line)){
        if(auto pos=line.find('#');pos!=line.npos)line.resize(pos);
        std::istringstream words(line);words.imbue(std::locale::classic());
        std::string name,parent,extra;if(!(words>>name))continue;
        require(bool(words>>parent)&&!(words>>extra),"expected pass-name and parent ordinal");
        std::size_t n{};auto parsed=std::from_chars(parent.data(),parent.data()+parent.size(),n);
        auto kind=names.find(name);
        require(kind!=names.end()&&parsed.ec==std::errc{}&&parsed.ptr==parent.data()+parent.size()&&n<=result.size(),"invalid pass DAG node");
        bounded(result.size()<compiler_limits(limits).max_passes,"pass DAG limit");result.push_back({kind->second,n});
    }
    return result;
}
inline Compilation compile_selected(const Program& p,std::string_view target,const TargetRegistry& r,Limits l,
                                    const std::vector<PassPlan>* dag){
    return dag?compile_to_dag(p,target,r,*dag,l):compile_to(p,target,r,l);
}
inline bool replay_compilation(const Program& source,const Compilation& c,const TargetRegistry& registry,Limits l={}){
    try{return replay_verified(source,c.verified,compiler_limits(l))&&registry.replay(c.verified.output,c.target,l);}
    catch(const std::exception&){return false;}
}
inline std::string serialize_compilation(const Compilation& c,Limits l={}){
    wire_detail::Writer w("HPGC1;",l);
    w.field(serialize_verified(c.verified,compiler_limits(l)));
    w.field(serialize_target(c.target,l));return w.take();
}
inline Compilation deserialize_compilation(std::string_view bytes,Limits l={}){
    wire_detail::Reader r(bytes,"HPGC1;",l);auto v=deserialize_verified(r.field(),compiler_limits(l));auto a=deserialize_target(r.field(),l);
    r.end();Compilation c{std::move(v),std::move(a)};require(serialize_compilation(c,l)==bytes,"noncanonical compilation wire");return c;
}
enum class Origin { Constructive, JointSynthesis, CheckedIR, VerifiedCompiler, HolEquation, Language };
inline const char* origin_name(Origin o){
    switch(o){case Origin::Constructive:return "constructive-extraction";case Origin::JointSynthesis:return "proof-directed-synthesis";
        case Origin::CheckedIR:return "checked-IR-compilation";case Origin::VerifiedCompiler:return "checked-compiler-example";case Origin::HolEquation:return "checked-HOL-equation";
        case Origin::Language:return "typed-language-denotations";}
    throw Error("invalid pipeline origin");
}
struct PipelineArtifact {
    Origin origin{Origin::CheckedIR};
    std::string source,source_evidence,profile;
    std::size_t height{};
    Compilation compilation;
};
inline TargetRegistry pipeline_targets(std::string_view profile={},Limits l={}){
    if(profile.empty())return standard_targets();
    auto p=parse_profile(profile,l);
    require(describe_profile(p)==profile,"noncanonical target profile");
    return standard_targets_with_profile(p);
}
inline PipelineArtifact extract_pipeline(std::string_view certificate,std::string_view target,
                                         std::string_view profile={},Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto extraction=extract_constructive(certificate,l);
    auto registry=pipeline_targets(profile,l);auto c=compile_selected(extraction.program,target,registry,l,dag);
    return {Origin::Constructive,std::string(certificate),serialize_constructive(extraction,l),std::string(profile),0,std::move(c)};
}
inline PipelineArtifact synthesize_pipeline(std::string_view source,std::size_t height,std::string_view target,
                                            std::string_view profile={},Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto out=synthesize_joint(source,height,l);
    if(!out.artifact)throw Error(out.diagnostic.message,out.diagnostic.status);
    auto registry=pipeline_targets(profile,l);
    auto c=compile_selected(out.artifact->program,target,registry,l,dag);
    return {Origin::JointSynthesis,std::string(source),serialize_synthesis(*out.artifact,l),std::string(profile),height,std::move(c)};
}
inline PipelineArtifact compile_ir_pipeline(const Program& p,std::string_view target,std::string_view profile={},Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto registry=pipeline_targets(profile,l);auto c=compile_selected(p,target,registry,l,dag);
    return {Origin::CheckedIR,serialize(p,l),{},std::string(profile),0,std::move(c)};
}
inline PipelineArtifact language_pipeline(std::string_view source,std::string_view target,std::string_view profile={},
                                         Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto frontend=lower_language(source,l);
    auto registry=pipeline_targets(profile,l);
    auto compilation=compile_selected(frontend.program,target,registry,l,dag);
    return {Origin::Language,std::string(source),serialize_language_frontend(frontend.frontend,l),
            std::string(profile),0,std::move(compilation)};
}
inline PipelineArtifact verified_compiler_pipeline(std::string_view target,std::string_view profile={},Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto e=compiler_example(l);
    require(replay_compiler_example(e,l),"compiler theorem replay failed");
    auto extraction=extract_constructive(e.compiler,l);
    auto registry=pipeline_targets(profile,l);auto c=compile_selected(extraction.program,target,registry,l,dag);
    return {Origin::VerifiedCompiler,std::move(e.compiler),std::move(e.preservation),std::string(profile),0,std::move(c)};
}
// Derive the exact equation of an explicitly named symbol from a closed
// universally quantified FSP1 claim. No existential or implication is a
// code-bearing equation. The actual kernel replay occurs in the equation SDK.
inline HOLEquation equation_from_claim(std::string_view proof,std::string name,Limits l={}){
    namespace fp=Firestone::proof;
    auto cert=fp::deserialize(proof,l);require(cert.claim.assumptions.empty(),"HOL extraction requires unconditional equation");
    auto claim=cert.claim.conclusion;Budget b(l);std::vector<fp::Term> formals;
    while(claim.op()==fp::Op::Forall){
        bounded(formals.size()<64,"HOL equation arity limit");
        auto fresh=fp::Term::free("pg_arg"+std::to_string(formals.size()),claim.binder_type());
        formals.push_back(fresh);claim=fp::instantiate(claim,fresh,b);
    }
    require(claim.op()==fp::Op::Equal&&claim.args().size()==2,"HOL claim is not a universal equation");
    auto lhs=claim.args()[0];std::vector<fp::Term> actual;
    while(lhs.op()==fp::Op::Apply){require(lhs.args().size()==2,"invalid HOL application");actual.push_back(lhs.args()[1]);lhs=lhs.args()[0];}
    std::reverse(actual.begin(),actual.end());
    require(lhs.op()==fp::Op::Constant&&lhs.symbol()==name&&actual==formals,"equation left side does not match the requested function and formal order");
    return {std::move(name),std::move(formals),claim.args()[1]};
}
inline std::string hol_source(std::string_view theory,std::string_view proof,std::string_view symbol,Limits l={}){
    wire_detail::Writer w("HPHS1;",l);w.field(theory);w.field(proof);w.field(symbol);return w.take();
}
inline PipelineArtifact hol_pipeline(std::string_view theory_bytes,std::string_view proof,std::string symbol,
                       std::string_view target,std::string_view profile={},Limits l={},const std::vector<PassPlan>* dag=nullptr){
    auto theory=Firestone::proof::deserialize_theory(theory_bytes,l);
    require(Firestone::proof::serialize_theory(theory,l)==theory_bytes,"noncanonical HOL theory");
    auto eq=equation_from_claim(proof,symbol,l);auto a=extract_hol_equation(theory,eq,proof,l);
    auto registry=pipeline_targets(profile,l);auto c=compile_selected(a.program,target,registry,l,dag);
    return {Origin::HolEquation,hol_source(theory_bytes,proof,symbol,l),serialize_hol_equation(a,l),std::string(profile),0,std::move(c)};
}
inline Program origin_program(const PipelineArtifact& a,Limits l={}){
    bounded(a.source.size()<=l.bytes&&a.source_evidence.size()<=l.bytes,"origin byte limit");
    if(a.origin!=Origin::JointSynthesis)require(a.height==0,"unexpected synthesis height");
    switch(a.origin){
        case Origin::Constructive:{
            auto x=deserialize_constructive(a.source_evidence,l);
            require(x.certificate==a.source&&replay_constructive(a.source,x,l),"exact constructive source mismatch");
            return x.program;}
        case Origin::JointSynthesis:{
            auto x=load_synthesis(a.source_evidence,a.source,a.height,{},l);
            return x.program;}
        case Origin::CheckedIR:require(a.source_evidence.empty(),"IR origin cannot claim theorem evidence");return Henpeck::proofgen::deserialize(a.source,l);
        case Origin::VerifiedCompiler:{
            require(replay_compiler_example({a.source,a.source_evidence},l),"source compiler theorem mismatch");
            return extract_constructive(a.source,l).program;}
        case Origin::HolEquation:{
            wire_detail::Reader r(a.source,"HPHS1;",l);auto tw=r.field(),proof=r.field(),name=r.field();r.end();
            require(hol_source(tw,proof,name,l)==a.source,"noncanonical HOL source");
            auto theory=Firestone::proof::deserialize_theory(tw,l);
            require(Firestone::proof::serialize_theory(theory,l)==tw,"noncanonical HOL theory");
            auto eq=equation_from_claim(proof,name,l);auto artifact=load_hol_equation(a.source_evidence,theory,eq,l);
            require(artifact.certificate==proof,"HOL source certificate mismatch");return artifact.program;}
        case Origin::Language:{
            auto stored=deserialize_language_frontend(a.source_evidence,l);
            auto expected=lower_language(a.source,stored.producer);
            require(expected.frontend==stored.files,"language frontend product mismatch");
            return std::move(expected.program);}
    }
    throw Error("unknown origin");
}
// Self-contained replay checks the embedded origin. An independent caller
// can require exact source, target or canonical profile by using the overload.
inline void check_pipeline(const PipelineArtifact& a,Limits l={}){
    auto p=origin_program(a,l);
    auto r=pipeline_targets(a.profile,l);
    require(replay_compilation(p,a.compilation,r,l),"ProofGen compilation replay failed");
}
inline bool replay_pipeline(const PipelineArtifact& a,Limits l={}){
    try{
        check_pipeline(a,l);
        return true;
    }catch(const std::exception&){return false;}
}
inline bool replay_pipeline(const PipelineArtifact& a,Origin origin,std::string_view source,std::string_view target,
                            std::string_view profile={},Limits l={}){
    return a.origin==origin&&a.source==source&&a.compilation.target.target==target&&a.profile==profile&&replay_pipeline(a,l);
}
inline std::string serialize_pipeline(const PipelineArtifact& a,Limits l={}){
    wire_detail::Writer w("HPPG1;",l);
    w.count(static_cast<std::size_t>(a.origin));w.field(a.source);w.field(a.source_evidence);w.count(a.height);w.field(a.profile);
    w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline PipelineArtifact deserialize_pipeline(std::string_view text,Limits l={}){
    wire_detail::Reader r(text,"HPPG1;",l);PipelineArtifact a;
    a.origin=static_cast<Origin>(r.count(static_cast<std::size_t>(Origin::Language)));
    a.source=r.field();a.source_evidence=r.field();a.height=r.count(l.nodes);a.profile=r.field();
    a.compilation=deserialize_compilation(r.field(),l);r.end();
    require(serialize_pipeline(a,l)==text,"noncanonical ProofGen pipeline");
    check_pipeline(a,l);return a;
}
// These SDK paths accept typed caller-owned contexts which cannot safely be
// inferred from a serialized theorem alone. On replay the original theory /
// plan / problem / objective are mandatory.
struct GeneralPipeline { SynthesisArtifact source; Compilation compilation; };
inline GeneralPipeline general_pipeline(const synthesis_detail::g::Plan& plan,const synthesis_detail::g::Problem& problem,
                                        const SynthesisCost& cost,std::string_view target,const TargetRegistry& r,Limits l={}){
    auto result=synthesize_general(plan,problem,cost,l);
    if(!result.artifact)throw Error(result.diagnostic.message,result.diagnostic.status);
    auto c=compile_to(result.artifact->program,target,r,l);return {std::move(*result.artifact),std::move(c)};
}
inline bool replay_general_pipeline(const synthesis_detail::g::Plan& plan,const synthesis_detail::g::Problem& problem,
                                    const SynthesisCost& cost,const GeneralPipeline& a,const TargetRegistry& r,Limits l={}){
    return replay_general(plan,problem,a.source,cost,l)&&replay_compilation(a.source.program,a.compilation,r,l);
}
inline std::string serialize_general_pipeline(const GeneralPipeline& a,Limits l={}){
    wire_detail::Writer w("HPGP1;",l);w.field(serialize_synthesis(a.source,l));w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline GeneralPipeline load_general_pipeline(std::string_view text,const synthesis_detail::g::Plan& plan,
                        const synthesis_detail::g::Problem& problem,const SynthesisCost& cost,const TargetRegistry& registry,Limits l={}){
    wire_detail::Reader r(text,"HPGP1;",l);auto source=load_general_synthesis(r.field(),plan,problem,cost,l);auto c=deserialize_compilation(r.field(),l);r.end();
    GeneralPipeline result{std::move(source),std::move(c)};require(replay_general_pipeline(plan,problem,cost,result,registry,l),"general pipeline replay failed");
    require(serialize_general_pipeline(result,l)==text,"noncanonical general pipeline");return result;
}
struct InductivePipeline {InductiveSynthesisArtifact source;Compilation compilation;};
inline InductivePipeline inductive_pipeline(const inductive_synthesis_detail::s::Plan& plan,const inductive_synthesis_detail::s::Problem& problem,
                                            std::string_view target,const TargetRegistry& r,Limits l={}){
    auto result=synthesize_inductive(plan,problem,l);
    if(!result.artifact)throw Error(result.diagnostic.message,result.diagnostic.status);
    auto c=compile_to(result.artifact->extraction.program,target,r,l);return {std::move(*result.artifact),std::move(c)};
}
inline bool replay_inductive_pipeline(const inductive_synthesis_detail::s::Plan& plan,const inductive_synthesis_detail::s::Problem& problem,
                                      const InductivePipeline& a,const TargetRegistry& r,Limits l={}){
    return replay_inductive_synthesis(plan,problem,a.source,l)&&replay_compilation(a.source.extraction.program,a.compilation,r,l);
}
inline std::string serialize_inductive_pipeline(const InductivePipeline& a,Limits l={}){
    wire_detail::Writer w("HPIP1;",l);w.field(serialize_inductive_synthesis(a.source,l));w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline InductivePipeline load_inductive_pipeline(std::string_view text,const inductive_synthesis_detail::s::Plan& plan,
                              const inductive_synthesis_detail::s::Problem& problem,const TargetRegistry& registry,Limits l={}){
    wire_detail::Reader r(text,"HPIP1;",l);auto source=load_inductive_synthesis(r.field(),plan,problem,l);auto c=deserialize_compilation(r.field(),l);r.end();
    InductivePipeline result{std::move(source),std::move(c)};require(replay_inductive_pipeline(plan,problem,result,registry,l),"inductive pipeline replay failed");
    require(serialize_inductive_pipeline(result,l)==text,"noncanonical inductive pipeline");return result;
}
struct EquationPipeline {HOLEquationArtifact source;Compilation compilation;};
inline EquationPipeline equation_pipeline(const Firestone::proof::Theory& theory,const HOLEquation& equation,
                        std::string_view certificate,std::string_view target,const TargetRegistry& r,Limits l={}){
    auto source=extract_hol_equation(theory,equation,certificate,l);
    auto c=compile_to(source.program,target,r,l);return {std::move(source),std::move(c)};
}
inline bool replay_equation_pipeline(const Firestone::proof::Theory& theory,const HOLEquation& equation,
                                    const EquationPipeline& a,const TargetRegistry& r,Limits l={}){
    return replay_hol_equation(theory,equation,a.source,l)&&replay_compilation(a.source.program,a.compilation,r,l);
}
inline std::string serialize_equation_pipeline(const EquationPipeline& a,Limits l={}){
    wire_detail::Writer w("HPEP1;",l);w.field(serialize_hol_equation(a.source,l));w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline EquationPipeline load_equation_pipeline(std::string_view text,const Firestone::proof::Theory& theory,const HOLEquation& equation,
                                    const TargetRegistry& registry,Limits l={}){
    wire_detail::Reader r(text,"HPEP1;",l);auto source=load_hol_equation(r.field(),theory,equation,l);auto c=deserialize_compilation(r.field(),l);r.end();
    EquationPipeline result{std::move(source),std::move(c)};require(replay_equation_pipeline(theory,equation,result,registry,l),"equation pipeline replay failed");
    require(serialize_equation_pipeline(result,l)==text,"noncanonical equation pipeline");return result;
}
}
