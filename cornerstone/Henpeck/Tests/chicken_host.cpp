#include "ChickenML/Host.hpp"
#include "Frontend/Frontend.hpp"
#include <iostream>
int main(int argc,char** argv){
#if defined(__unix__) || defined(__APPLE__)
    if(argc!=4)return 2;
    henpeck::Session s;
    Henpeck::ChickenML::Module module;
    module.runtime=argv[1];module.parser=argv[2];module.source=argv[3];
    s.register_tactic("chicken",Henpeck::ChickenML::module_tactic(module));
    henpeck::Workspace w(std::move(s));
    w.load("theory T:HOL { theorem id:forall p:Bool,p->p proof {intro p; chicken;} }");
    if(w.session().proofs().size()!=1)return 1;
    bool failed=false;
    try{w.load("theory B:HOL { theorem no:false proof {chicken;} }");}catch(const std::exception&){failed=true;}
    if(!failed)return 1;
    std::cout<<"ChickenML source via Shiba parser to Henpeck kernel passed\n";
#else
    (void)argc;(void)argv;return 77;
#endif
}
