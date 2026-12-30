#include <Frontend/Frontend.hpp>
#include <Frontend/Dependent.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
namespace lp=Firestone::proof;
std::string read(const std::string& p){
    std::ifstream in(p);if(!in)throw std::runtime_error("cannot open "+p);
    return {std::istreambuf_iterator<char>(in),{}};
}
int main(int argc,char** argv){
    try{
        if(argc!=3)return 2;
        henpeck::Workspace w;w.load(read(argv[1]));unsigned count=0;
        for(auto& x:w.session().proofs()){
            auto& p=x.second;
            auto checked=lp::check_serialized(p.theory,lp::serialize(p.certificate),{{},true});
            if(!checked||!checked.theorem->dependencies().empty()||checked.theorem->judgment()!=p.certificate.claim)
                throw std::runtime_error("HOL replay failed: "+x.first);
            ++count;
        }
        auto d=henpeck::DependentParser(read(argv[2])).parse();unsigned inductive=0;
        for(auto& x:d.artifacts){
            if(!henpeck::ind::check_serialized(x.second))throw std::runtime_error("FHI1 replay failed: "+x.first);
            ++inductive;
        }
        if(count<17||inductive<4)throw std::runtime_error("missing theory lemmas");
        std::cout<<count<<" axiom-free HOL laws; "<<inductive<<" checked inductive terms and laws\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
