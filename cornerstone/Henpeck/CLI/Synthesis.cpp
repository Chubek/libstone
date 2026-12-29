#include "Synthesis.hpp"
#include "../Algorithms/Synthesis/EvidenceWire.hpp"
#include "../Algorithms/Synthesis/Sygus.hpp"
#include "../Algorithms/Synthesis/JointSygus.hpp"
#include "../Algorithms/Synthesis/GeneralWire.hpp"
#include "../Algorithms/Synthesis/NativeSearch.hpp"
#include "../Algorithms/Synthesis/X86Backend.hpp"
#include <iostream>
#include <filesystem>
namespace fs=std::filesystem;
std::string read_file(const fs::path&,std::size_t);
void write_file(const fs::path&,const std::string&);
namespace henpeck::cli {
int synth(const fs::path& input,const fs::path& output,std::size_t height){
    namespace s=algorithms::synthesis;
    namespace p=Firestone::proof;
    p::Limits limits;
    p::require(height>0,"synthesis height must be positive");
    p::bounded(height<=32,"synthesis height limit");
    auto problem=s::parse_sygus(read_file(input,limits.bytes),limits);
    p::Theory theory;
    s::SearchLimits search;search.depth=height;
    auto r=s::cegis(theory,problem.query,search,s::default_verifier(),{},limits);
    if(!r.proof){
        auto exhausted=s::certify_exhaustive(theory,problem.query,height,{},{},r.counterexamples,{},limits);
        if(exhausted.diagnostic.status==p::Status::Checked){
            std::cout<<(exhausted.evidence.entire_grammar?"INFEASIBLE (finite grammar)":"INFEASIBLE WITHIN HEIGHT "+std::to_string(height))<<"\n";
            if(!output.empty()){
                if(!fs::create_directory(output))throw p::Error("output directory already exists");
                write_file(output/"exhaustion.hse",s::serialize_exhaustive(exhausted.evidence,limits));
                write_file(output/"candidate.fst",p::serialize_theory(theory,limits));
            }
            return 1;
        }
        const auto& diagnostic=exhausted.diagnostic;
        if(r.status==p::Status::Unknown&&diagnostic.status==p::Status::ResourceLimit)
            std::cout<<p::status_name(diagnostic.status)<<": "<<diagnostic.message<<"\n";
        else std::cout<<p::status_name(r.status)<<": "<<r.diagnostic<<"\n";
        return 1;
    }
    p::require(r.candidate&&s::verify(theory,problem.query,*r.candidate,*r.proof,{},limits),"candidate proof failed replay");
    auto min=s::certify_exhaustive(theory,problem.query,r.candidate->depth(),r.candidate,r.proof,r.counterexamples,{},limits);
    std::cout<<"CHECKED "<<problem.function<<": "<<p::print(*r.candidate)<<"\n";
    if(min.diagnostic.status==p::Status::Checked)std::cout<<"MINIMUM HEIGHT "<<r.candidate->depth()<<"\n";
    if(!output.empty()){
        auto type=p::serialize_theory(theory,limits),proof=p::serialize(*r.proof,limits);
        if(!fs::create_directory(output))throw p::Error("output directory already exists");
        write_file(output/"candidate.fst",type);write_file(output/"candidate.fsp",proof);
        write_file(output/"candidate.txt",p::print(*r.candidate)+"\n");
        if(min.diagnostic.status==p::Status::Checked)
            write_file(output/"exhaustion.hse",s::serialize_exhaustive(min.evidence,limits));
    }
    return 0;
}
int synth_joint(const fs::path& input,const fs::path& output,std::size_t height){
    namespace g=algorithms::synthesis::general;
    namespace p=Firestone::proof;
    p::Limits limits;
    auto joint=g::parse_joint_sygus(read_file(input,limits.bytes),limits);
    g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
    auto result=g::solve(plan,joint.problem);
    std::cout<<p::status_name(result.diagnostic.status)<<": "<<result.diagnostic.message<<"\n";
    if(result.evidence.candidate){
        for(std::size_t i=0;i<result.evidence.candidate->size();++i)
            std::cout<<plan.domain().targets[i].name<<": "<<p::print(result.evidence.candidate->at(i))<<"\n";
    }
    if(!output.empty()&&(result.evidence.candidate||result.evidence.infeasible)){
        if(!fs::create_directory(output))throw p::Error("output directory already exists");
        write_file(output/"plan.hgp",g::serialize_plan(plan,limits));
        write_file(output/"evidence.hge",g::serialize_evidence(result.evidence,limits));
        write_file(output/"synthesizer.hpp",g::emit_cpp(plan,"generated",limits));
        write_file(output/"theory.fst",p::serialize_theory(plan.theory(),limits));
        if(result.evidence.proof)write_file(output/"candidate.fsp",p::serialize(*result.evidence.proof,limits));
    }
    return result.evidence.candidate?0:1;
}
int synth_replay(const fs::path& input,const fs::path& evidence,bool joint,std::size_t height){
    namespace s=algorithms::synthesis;
    namespace g=s::general;
    namespace p=Firestone::proof;
    p::Limits limits;
    auto source=read_file(input,limits.bytes),bytes=read_file(evidence,limits.bytes);
    p::Diagnostic result{p::Status::Unknown,"",{}};
    if(joint){
        auto problem=g::parse_joint_sygus(source,limits);
        const g::Plan plan(p::Theory{},std::move(problem.domain),height,limits);
        result=g::replay_serialized(plan,problem.problem,{},bytes,{},limits);
    }else{
        auto problem=s::parse_sygus(source,limits);
        result=s::replay_exhaustive(p::Theory{},problem.query,bytes,{},limits);
    }
    std::cout<<p::status_name(result.status)<<": "<<result.message<<"\n";
    return result.status==p::Status::Checked?0:1;
}
int synth_native(const fs::path& input,const fs::path& objective,const fs::path& output,std::size_t height){
    namespace g=algorithms::synthesis::general;
    namespace p=Firestone::proof;
    p::Limits limits;
    auto joint=g::parse_joint_sygus(read_file(input,limits.bytes),limits);
    g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
    g::CostProgram cost{{{{g::CostOp::Nodes}}}};
    if(!objective.empty())cost=g::deserialize_cost(read_file(objective,limits.bytes),limits);
    auto schedule=g::compile_schedule(plan,cost,g::Order::Cost,limits);
    auto result=g::run_schedule(plan,joint.problem,schedule,cost);
    std::cout<<p::status_name(result.diagnostic.status)<<": "<<result.diagnostic.message<<"\n";
    if(!output.empty()){
        if(!fs::create_directory(output))throw p::Error("output directory already exists");
        write_file(output/"native.hpp",g::emit_native(plan,schedule,cost,"native",limits));
        write_file(output/"cost.hcp",g::serialize_cost(cost,limits));
        write_file(output/"plan.hgp",g::serialize_plan(plan,limits));
        if(result.evidence.candidate||result.evidence.infeasible)
            write_file(output/"evidence.hge",g::serialize_evidence(result.evidence,limits));
    }
    return result.evidence.candidate?0:1;
}
int synth_native_replay(const fs::path& input,const fs::path& objective,const fs::path& evidence,std::size_t height){
    namespace g=algorithms::synthesis::general;
    namespace p=Firestone::proof;
    p::Limits limits;
    auto joint=g::parse_joint_sygus(read_file(input,limits.bytes),limits);
    const g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
    const auto cost=g::deserialize_cost(read_file(objective,limits.bytes),limits);
    auto result=g::replay_serialized(plan,joint.problem,cost,read_file(evidence,limits.bytes),{},limits);
    std::cout<<p::status_name(result.status)<<": "<<result.message<<"\n";
    return result.status==p::Status::Checked?0:1;
}
int synth_x86(const fs::path& input,const fs::path& output,std::size_t height){
    namespace s=algorithms::synthesis;
    namespace x=s::general::x86;
    namespace p=Firestone::proof;
    p::Limits limits;
    auto task=s::parse_sygus(read_file(input,limits.bytes),limits);
    const auto& formals=task.query.function->parameters;
    x::validate_formals(formals);p::require(task.query.result.type()==x::word(),"x86 result must be BV64");
    p::Theory theory;s::SearchLimits search;search.depth=height;
    // Unsupported terms cannot enter the machine profile; filtering never
    // establishes source infeasibility or permits an unverified binary.
    auto result=s::cegis(theory,task.query,search,s::default_verifier(),{},limits,{},
        [&](const p::Term& term,p::Budget& budget){return x::encodable(theory,term,formals,budget);});
    if(!result.candidate||!result.proof){std::cout<<p::status_name(result.status)<<": "<<result.diagnostic<<"\n";return 1;}
    p::require(s::verify(theory,task.query,*result.candidate,*result.proof),"source candidate failed replay");
    auto machine=x::compile(theory,*result.candidate,formals,{},limits);
    p::require(x::verify_bytes(theory,*result.candidate,formals,machine,{},limits).status==p::Status::Checked,"machine bytes failed replay");
    std::cout<<"CHECKED x86-64 "<<task.function<<": "<<p::print(*result.candidate)<<" ("<<machine.code.size()<<" bytes)\n";
    if(!output.empty()){
        if(!fs::create_directory(output))throw p::Error("output directory already exists");
        write_file(output/"machine.bin",std::string(machine.code.begin(),machine.code.end()));
        write_file(output/"machine.hxm",x::serialize(machine,limits));
        write_file(output/"candidate.fsp",p::serialize(*result.proof,limits));
        write_file(output/"candidate.fst",p::serialize_theory(theory,limits));
    }
    return 0;
}
int synth_x86_replay(const fs::path& input,const fs::path& source_proof,const fs::path& machine_evidence,const fs::path& binary){
    namespace s=algorithms::synthesis;
    namespace x=s::general::x86;
    namespace p=Firestone::proof;
    p::Limits limits;p::Theory theory;
    auto task=s::parse_sygus(read_file(input,limits.bytes),limits);
    auto proof=p::deserialize(read_file(source_proof,limits.bytes),limits);
    auto machine=x::deserialize(read_file(machine_evidence,limits.bytes),limits);
    auto bytes=read_file(binary,limits.bytes);
    p::require(machine.code==x::Bytes(bytes.begin(),bytes.end()),"binary bytes differ from machine evidence");
    const auto& conclusion=machine.equality.claim.conclusion;
    p::require(conclusion.op()==p::Op::Equal,"invalid machine equality claim");
    const auto& body=conclusion.args()[0];
    p::require(s::verify(theory,task.query,body,proof),"source candidate failed replay");
    auto result=x::verify_bytes(theory,body,task.query.function->parameters,machine,{},limits);
    std::cout<<p::status_name(result.status)<<": "<<result.message<<"\n";
    return result.status==p::Status::Checked?0:1;
}
}
