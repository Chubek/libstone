#include "Synthesis.hpp"
#include "../Algorithms/Synthesis/Exhaustive.hpp"
#include "../Algorithms/Synthesis/Sygus.hpp"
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
    }
    return 0;
}
}
