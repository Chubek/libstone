#include "Frontend/Language.hpp"
#include <iostream>
int main(){
    using namespace henpeck;
    const auto source="language E { root exp; sort exp:Int; constructor L(x:Int):exp=x; "
                      "constructor A(x:exp,y:exp):exp=x+y; "
                      "law literal_exact:forall x:Int,eval_L(x)=x proof {intro x; reflexivity;} "
                      "law literal_cases:(eval_L(0)=0 || eval_L(0)=0) -> eval_L(0)=0 "
                      "proof {intro h; cases h as l, r; exact l; exact r;} }";
    auto model=LanguageParser(source).parse();
    if(model.laws.size()!=4)return 1;
    const auto& law=model.laws.back();
    if(!lp::Kernel().check(model.language.theory(),law.proof,{{},false}))return 1;
    auto dsl=plugins::DSLGen(model.language);
    const auto evaluated=dsl.evaluate(" A(L(7), L(12)) ");
    if(evaluated.value!=lp::Integer(19)||evaluated.canonical!="A(L(7),L(12))")return 1;
    if(dsl.generate(model.laws).empty()||plugins::CCLog(model.language).generate(model.laws).empty())return 1;
    lp::Limits limits;
    limits.bits=3;
    auto small=LanguageParser(source,limits).parse();
    auto bounded=plugins::DSLGen(small.language);
    if(bounded.canonicalize("A(L(7), L(7))")!="A(L(7),L(7))")return 1;
    try{
        (void)bounded.evaluate("A(L(7),L(7))");
        return 1;
    }catch(const lp::Error& e){
        if(e.status()!=lp::Status::ResourceLimit)return 1;
    }
    try{
        (void)bounded.canonicalize("L(8)");
        return 1;
    }catch(const lp::Error& e){
        if(e.status()!=lp::Status::ResourceLimit)return 1;
    }
    bool bad=false;
    try{LanguageParser("language E { root exp; sort exp:Int; constructor L(x:Int):exp=x; law bad:false proof {auto;} }").parse();}catch(const std::exception&){bad=true;}
    if(!bad)return 1;
    std::cout<<"checked language frontend and generator dispatch passed\n";
}
