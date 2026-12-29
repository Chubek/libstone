#include "SDK/Embedding.hpp"
#include <iostream>
int main(){
    using namespace henpeck;
    auto registry=std::make_shared<Henpeck::sdk::Registry>();
    registry->add("proof",HENPECK_PLUGIN_PROVER,[](const Henpeck::sdk::Request& r){return Henpeck::sdk::tactic_candidate(r,"auto");});
    Session s;
    bind_extension(s,registry,"proof","mytactic");
    Workspace w(std::move(s));
    w.load("theory T:HOL { theorem id:forall p:Bool,p->p proof {mytactic;} }");
    if(w.session().proofs().size()!=1)return 1;
    bool reject=false;
    try{w.load("theory B:HOL { theorem bad:false proof {mytactic;} }");}catch(const std::exception&){reject=true;}
    if(!reject)return 1;
    std::cout<<"workspace extension dispatch passed\n";
}
