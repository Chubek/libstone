#include "Algorithms/Algorithms.hpp"
#include "Frontend/Frontend.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
int main(int argc,char** argv){
    using namespace henpeck;
    if(argc!=2)return 2;
    if(algorithms::families().size()!=15)return 1;
    Session s;
    algorithms::register_tactics(s);
    for(const auto& family:algorithms::families()){
        std::istringstream names(family.tactics);
        std::string name;
        while(std::getline(names,name,','))
            if(!s.tactic(name))return 1;
    }
    bool limited=false;
    lp::Limits exhausted;
    exhausted.steps=0;
    try{
        s.tactic("algorithm_solve")(s.theory(),{{},lp::Term::truth(true)},s.policy(),exhausted);
    }catch(const lp::Error& e){
        limited=e.status()==lp::Status::ResourceLimit;
    }
    if(!limited)return 1;
    auto previous=s.revision();
    bool rejected=false;
    try{algorithms::register_tactics(s);}catch(const lp::Error&){rejected=true;}
    if(!rejected||s.revision()!=previous)return 1;
    std::ifstream in(argv[1]);
    if(!in)return 2;
    std::string source{std::istreambuf_iterator<char>(in),{}};
    Workspace w(std::move(s));
    try{w.load(source);}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
    if(w.session().proofs().size()!=13)return 1;
    for(const auto& proof:w.session().proofs())
        if(!lp::Kernel().check(proof.second.theory,proof.second.certificate))return 1;
    std::cout<<"all 12 named algorithms and the portfolio independently replayed\n";
}
