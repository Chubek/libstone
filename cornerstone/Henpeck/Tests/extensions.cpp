#include "SDK/Embedding.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "failed " << #x << '\n'; return 1; } } while(false)
int main(){
    using namespace henpeck;
    using namespace Henpeck::sdk;
    auto registry=std::make_shared<Henpeck::sdk::Registry>();
    registry->add("provider.auto",HENPECK_PLUGIN_PROVER,[](const Request& r){return tactic_candidate(r,"auto");});
    registry->add("provider.filter",HENPECK_PLUGIN_FILTER,[](const Request& r){return r.presentation;});
    registry->add("provider.bad",HENPECK_PLUGIN_PROVER,[](const Request&){return std::string("invalid certificate");});
    Session s;
    const auto rejects_binding=[&](const char* provider,const char* alias){
        try{bind_extension(s,registry,provider,alias);}catch(const lp::Error&){return true;}
        return false;
    };
    CHECK(rejects_binding("provider.filter","mytactic"));
    CHECK(rejects_binding("provider.auto","not.a.tactic"));
    CHECK(rejects_binding("provider.auto","intro"));
    CHECK(rejects_binding("provider.auto","cases"));
    CHECK(rejects_binding("provider.auto","auto"));
    bind_extension(s,registry,"provider.auto","mytactic");
    CHECK(rejects_binding("provider.auto","mytactic"));
    bind_extension(s,registry,"provider.bad","bad_tactic");
    Workspace w(std::move(s));
    w.load("theory T:HOL { theorem id:forall p:Bool,p->p proof {mytactic;} }");
    const auto load_error=[&](std::string_view source){
        try{w.load(source);}catch(const SourceError& e){return std::string(e.what());}
        return std::string{};
    };
    CHECK(load_error("theory B:HOL { theorem bad:false proof {mytactic;} }").find("tactic could not close goal")!=std::string::npos);
    CHECK(load_error("theory C:HOL { theorem bad:true proof {bad_tactic;} }").find("extension provider.bad:")!=std::string::npos);
    CHECK(registry->remove("provider.auto"));
    CHECK(load_error("theory D:HOL { theorem bad:true proof {mytactic;} }").find("unknown extension")!=std::string::npos);
    CHECK(w.session().proofs().size()==1&&w.modules().size()==1);
    std::cout<<"workspace extension dispatch passed\n";
}
