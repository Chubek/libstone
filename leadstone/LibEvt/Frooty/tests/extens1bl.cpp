#include <libevt/frooty_extens1bl.hpp>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace libevt::frooty;
int main(){
    struct Script{ScriptLanguage lang;const char* body;const char* bad;};
    Script scripts[]={
        {ScriptLanguage::ccamr,"return extens1bl('frooty.publish',extens1bl('frooty.payload'))","extens1bl('frooty.publish','must-not-commit'); error('bad')"},
        {ScriptLanguage::lazuli,"extens1bl('frooty.publish',extens1bl('frooty.payload'))","extens1bl('frooty.publish','must-not-commit'); raise 'bad'"},
        {ScriptLanguage::xtl,"extens1bl frooty.publish [extens1bl frooty.payload]","extens1bl frooty.publish must-not-commit; error bad"}
    };
    unsigned available=0;
    auto ir=parse("run 2; timer t every 1 priority 1 emit hit;");auto proof=compile(ir);
    for(auto& script:scripts){
        if(!script_available(script.lang))continue;
        ++available;std::vector<std::string> out;
        Routes routes;routes.bind("hit",script_handler(script.lang,script.body,[&](const Event& event,std::string_view message){
            if(event.timer!="t")throw std::runtime_error("bad route");
            out.emplace_back(message);
        }));
        auto events=execute(ir,proof,EVT_VIRTUAL,[&](const Event& e,uint64_t observed){routes.dispatch(e,observed);});
        if(events.size()!=2||out!=std::vector<std::string>{"hit","hit"})return 1;
        auto bad=script_handler(script.lang,script.bad,[&](const Event&,std::string_view){out.emplace_back("unexpected");});
        bool rejected=false;try{execute(ir,proof,EVT_VIRTUAL,bad);}catch(const std::exception&){rejected=true;}
        if(!rejected||out.size()!=2)return 2;
    }
    std::cout<<available<<" real Extens1bl interpreters passed Frooty route tests\n";
    return available?0:77;
}
