#include <replgen/replgen.hpp>
#include <replgen/ccamr.hpp>
#ifdef REPLGEN_WITH_XTL
#include <replgen/xtl.hpp>
#endif
#include <cassert>
#include <chrono>
#include <iostream>
#include <filesystem>
#include <thread>
using namespace replgen;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv){
    check(argc==2,"plugin argument");
    auto lua=make_lua();
    auto a=checked_analysis(*lua,"if true then\n  local x = (1+2)\nend");
    check(a.state==ParseState::complete&&a.nodes.size()>=3&&a.pairs.size()==1,"Lua AST and lexical bracket data");
    check(lua->analyze("if true then").state==ParseState::incomplete,"Lua incomplete");
    check(lua->analyze("local = 1").state==ParseState::invalid,"Lua invalid");
    check(lua->analyze("return '(not a pair)'").pairs.empty(),"ignore string brackets");
    Editor e;e.set("if true then\n  local x = (1+2)\nend");e.move(20);
    check(e.expand(a)&&e.selection.has_value(),"select AST node");
    auto first=e.selection;check(e.expand(a)&&e.selection->size()>first->size(),"expand AST parent");
    auto original=e.text;check(e.duplicate_block(a)&&e.text.size()>original.size(),"duplicate AST");check(e.undo()&&e.text==original,"undo block");
    e.set("a😀é");e.move(e.text.size());e.erase(true);check(e.text=="a😀","grapheme deletion");
    check(!e.replace({2,3},""),"reject partial UTF8 edit");
    auto temp=std::filesystem::temp_directory_path()/("replgen-test-"+std::to_string(::getpid()));
    std::filesystem::create_directory(temp);::chmod(temp.c_str(),0700);
    {
        History h(temp/"history.zdb");h.remember("return 12");h.remember("return 12");h.remember("return 13");
        h.remember(" secret");h.remember("@secret");auto v=h.suggest("return 1");
        check(v.size()==2&&v.front().text=="return 12","rank by frequency/recency");
        Settings settings;settings.vi=true;settings.indent=4;h.save(settings);
        bool locked=false;try{History second(temp/"history.zdb");}catch(...){locked=true;}
        check(locked,"concurrent database lock");
    }
    {
        History h(temp/"history.zdb");Settings settings;h.restore(settings);
        check(settings.vi&&settings.indent==4&&h.recent().size()==2,"ZethaDB reopen settings/history");
        h.forget();check(h.recent().empty(),"clear history");
    }
    {History h(temp/"history.zdb");check(h.recent().empty(),"forget survives reopen");}
    std::filesystem::remove_all(temp);
    Workspace w(make_lua);auto& s=w.current();
    s.editor.set("x = 42; function f() return x end");check(w.submit(s),"Lua first evaluation");
    s.editor.set("return f()");check(w.submit(s)&&s.log.back()=="42","retained Lua globals and closures");
    s.editor.set("print('hello')");check(w.submit(s)&&s.log.back()=="hello","Lua output sink");
    w.new_tab("two");auto& second=w.current();second.editor.set("return x");check(w.submit(second)&&second.log.back()=="repl> return x","isolated tab");
    w.split();check(w.tabs[1].panes.size()==2,"split");
    w.select(0);
    w.registry.script_engine("ccamr",lua_directive);
    w.registry.script("ccamr","script","return repl_args");
    s.editor.set("@script a; b");check(w.submit(s)&&s.log.back()=="a; b","Lua script directive args");
    load_native(w.registry,argv[1]);s.editor.set("@nativeecho hello");check(w.submit(s)&&s.log.back()=="hello","native directive");
    bool rejected=false;try{load_native(w.registry,argv[1]);}catch(...){rejected=true;}check(rejected,"duplicate plugin rejected");
    rejected=false;try{w.registry.directive("quit",[](auto&,auto){return Result{};});}catch(...){rejected=true;}check(rejected,"reserved name");
    s.editor.set("while true do end");check(w.submit(s,false,true),"background submit");
    s.cancelled=true;
    for(int i=0;s.running()&&i<200;++i){std::this_thread::sleep_for(std::chrono::milliseconds(5));w.poll();}
    check(!s.running(),"cancellation ends worker");
    s.editor.set("return f()");check(w.submit(s)&&s.log.back()=="42","VM reusable after cancellation");
    s.clear_log();s.stream("hello");s.stream(" world\n");check(s.log.back()=="hello world","stream fragments preserve lines");
    // TTyPack canvas + event delivery exercises the same widget used in App.
    Terminal term(w,[]{});term.set_rect({0,0,90,25});
    ui::Canvas c({0,0,90,25});term.paint(c);
    auto has=[&](std::string_view needle){for(auto& t:c.texts())if(t.value.find(needle)!=t.value.npos)return true;return false;};
    check(has("2:two"),"tab painted");
    auto click=std::find_if(c.texts().begin(),c.texts().end(),[](auto& t){return t.value.find("2:two")!=t.value.npos;});
    check(term.handle(input::Mouse{0,0,static_cast<unsigned>(click->x+1),1,true,false})&&w.focused==1,"mouse tab");
    check(term.handle(input::Key{57364})&&w.configuring,"keyboard config");
    auto old=w.settings.vi;term.handle(input::Key{13});check(w.settings.vi!=old,"keyboard toggle");
    term.handle(input::Key{27});check(!w.configuring,"exit settings");
    auto& active=w.current();term.handle(input::Paste{"return 7\nreturn 8"});
    check(active.editor.text=="return 7\nreturn 8","paste never executes");
    active.editor.clear();
    w.select(0);s.editor.set("return (42)");s.editor.move(7);
    ui::Canvas match({0,0,90,25});term.paint(match);
    bool opening=false,closing=false;
    for(auto& t:match.texts())if(t.style.attributes&static_cast<unsigned>(ttytk::CellAttribute::Inverse)){
        if(t.value=="(")opening=true;if(t.value==")")closing=true;
    }
    check(opening&&closing,"both matching brackets rendered");
#ifdef REPLGEN_WITH_XTL
    auto tcl=make_tcl();std::atomic_bool cancelled{false};std::string output;
    Execution ctx{[&](auto v){output+=v;},cancelled};
    auto t=checked_analysis(*tcl,"set x {abc}");check(t.state==ParseState::complete&&t.pairs.size()&&t.nodes.size()>1,"Xtl parser ranges");
    check(tcl->analyze("set x {abc").state==ParseState::incomplete,"Xtl incomplete");
    check(tcl->evaluate("set x 4",ctx).ok&&tcl->evaluate("expr {$x+3}",ctx).text=="7","persistent Xtl state");
    check(tcl->evaluate("puts hello",ctx).ok&&output=="hello\n","Tcl sink");
    register_xtl_scripts(w.registry);w.registry.script("xtl","tclscript","set repl_args");
    s.editor.set("@tclscript a; b");check(w.submit(s)&&s.log.back()=="a; b","Xtl script data, not code");
#endif
    std::cout<<"REPLGen integration checks passed\n";
}
