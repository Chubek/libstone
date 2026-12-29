#include "Frontend/Language.hpp"
#include <iostream>
int main(){
    using namespace henpeck;
    auto model=LanguageParser("language E { root exp; sort exp:Int; constructor L(x:Int):exp=x; constructor A(x:exp,y:exp):exp=x+y; law literal_exact:forall x:Int,eval_L(x)=x proof {auto;} }").parse();
    if(model.laws.size()!=3)return 1;
    auto dsl=plugins::DSLGen(model.language);
    if(dsl.evaluate("A(L(7),L(12))").value!=lp::Integer(19))return 1;
    if(dsl.generate(model.laws).empty()||plugins::CCLog(model.language).generate(model.laws).empty())return 1;
    bool bad=false;
    try{LanguageParser("language E { root exp; sort exp:Int; constructor L(x:Int):exp=x; law bad:false proof {auto;} }").parse();}catch(const std::exception&){bad=true;}
    if(!bad)return 1;
    std::cout<<"checked language frontend and generator dispatch passed\n";
}
