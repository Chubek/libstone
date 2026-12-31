#include <libevt/evt.hpp>
#ifdef LIBEVT_HAS_UV
#include <libevt/uv.h>
#endif
#ifdef TEST_FROOTY
#include <libevt/frooty.hpp>
#endif
#ifdef LIBEVT_HAS_EXTENS1BL
#include <libevt/frooty_extens1bl.hpp>
#endif
int main(){
    libevt::Loop loop(EVT_VIRTUAL);int value=0;
    loop.after(3,[&](evt_loop*,evt_id){++value;});loop.advance(3);
    if(value!=1)return 1;
#ifdef LIBEVT_HAS_UV
    libevt::Loop uv(EVT_UV);if(!evt_uv_loop(uv.get())||!uv_version())return 2;
#endif
#ifdef TEST_FROOTY
    using namespace libevt::frooty;
    auto ir=parse("run 1; timer t after 1 priority 0 emit hit;");auto p=compile(ir);
    if(run(ir,p).size()!=1)return 3;
#ifdef LIBEVT_HAS_EXTENS1BL
    if(script_available(ScriptLanguage::ccamr)){
        int n=0;
        auto h=script_handler(ScriptLanguage::ccamr,"return extens1bl('frooty.publish','hi')",
            [&](const Event&,std::string_view s){if(s=="hi")++n;});
        execute(ir,p,EVT_VIRTUAL,h);if(n!=1)return 4;
    }
#endif
#endif
}
