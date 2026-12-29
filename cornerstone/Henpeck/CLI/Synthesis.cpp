#include "Synthesis.hpp"
#include "../Algorithms/Synthesis/EvidenceWire.hpp"
#include "../Algorithms/Synthesis/Sygus.hpp"
#include "../Algorithms/Synthesis/JointSygus.hpp"
#include "../Algorithms/Synthesis/GeneralWire.hpp"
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
}
