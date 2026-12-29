#include "Frontend/Frontend.hpp"
#include "Frontend/Dependent.hpp"
#include "Frontend/Language.hpp"
#include <random>
#include <iostream>
int main(){
    using namespace henpeck;
    std::mt19937 rng(6278);
    const std::string hol="theory T: HOL { theorem id:forall p:Bool,p->p proof {auto;} }";
    const std::string dtt="theory X:DTT { family V(1); constructor N():V(0); theorem n:V(0)=N(); }";
    const std::string lang="language X { root x; sort x:Int; constructor L(v:Int):x=v; }";
    lp::Limits limits;limits.steps=10000;limits.depth=48;limits.nodes=500;
    for(unsigned i=0;i<2000;++i){
        std::string s=i%3==0?hol:i%3==1?dtt:lang;
        for(unsigned j=0;j<1+rng()%5;++j){
            auto pos=rng()%s.size();
            if(rng()%2)s[pos]=static_cast<char>(rng()%256);
            else s.insert(pos,1,static_cast<char>(rng()%128));
        }
        try{
            if(i%3==0){
                Workspace w{Session(lp::Logic::ClassicalHOL,{},limits)};w.load(s);
                for(const auto& item:w.session().proofs())if(!lp::Kernel().check(item.second.theory,item.second.certificate,{},limits))return 1;
            }else if(i%3==1){
                auto m=DependentParser(s,limits).parse();
                for(const auto& item:m.artifacts){
                    bool ok=item.second.compare(0,5,"FHI1;")==0?bool(ind::check_serialized(item.second,limits)):bool(dt::check_serialized(item.second,limits));
                    if(!ok)return 1;
                }
            }else{
                auto m=LanguageParser(s,limits).parse();
                for(const auto& law:m.laws)if(!lp::Kernel().check(m.language.theory(),law.proof,{},limits))return 1;
            }
        }catch(const std::exception&){/* malformed or exhausted candidates */ }
    }
    std::cout<<"2000 mutated source files, all admitted certificates replayed\n";
}
