#include <archlld/extensions.hpp>
#include <iostream>
#include <stdexcept>
using namespace archlld::ext;
namespace {
int checks=0;
void check(bool b,const char* why){++checks;if(!b)throw std::runtime_error(why);}
template<class F> void reject(F f){bool ok=false;try{f();}catch(const std::exception&){ok=true;}check(ok,"expected rejection");}
}
int main() try {
    auto ld=parse_ld(R"(/* test */ ENTRY(_start)
 INPUT(main.o "another object.o")
 SECTIONS {
 .text 0x401000 : { KEEP(init.o(.init)) *(.text .text.*) }
 .data : { *(.data) }
 /DISCARD/ : { *(.note*) }
 })");
    check(ld.entry=="_start","entry");
    check(ld.inputs.size()==2 && ld.inputs[1]=="another object.o","inputs");
    check(ld.sections.size()==3 && ld.sections[0].address==0x401000,"layout");
    check(ld.sections[0].patterns.size()==3 && ld.sections[0].patterns[0].keep,"KEEP");
    check(glob(".text.*",".text.foo") && !glob(".text.*",".data.foo"),"glob");
    check(glob("a?c","abc") && !glob("a?c","ac"),"glob question");
    reject([]{(void)parse_ld("INCLUDE unsafe");});
    reject([]{(void)parse_ld("ENTRY(a) ENTRY(b)");});
    reject([]{(void)parse_ld("SECTIONS { .text : { *(.text) } .text : { *(.foo) } }");});
    reject([]{(void)parse_ld("SECTIONS { .text : { *(.text) }");});
    reject([]{(void)parse_ld("SECTIONS { .text ALIGN(4) : { *(.text) } }");});
    reject([]{(void)parse_ld("/* unfinished");});
    Registry registry;
    registry.add("lto",[](const Facts& f){return ScriptPolicy{{Action::keep,f.at("entry"),""},{Action::align,".text","16"}};});
    auto p=registry.evaluate("lto",{{"entry","_start"}});
    check(p.size()==2 && p[0].target=="_start","native policy");
    reject([&]{registry.add("lto",[](const Facts&){return ScriptPolicy{};});});
    reject([]{validate({{Action::keep,".foo",""},{Action::discard,".foo",""}});});
    reject([]{validate({{Action::align,".foo","3"}});});
    reject([]{validate({{Action::entry,"a",""},{Action::entry,"b",""}});});
    registry.add_filter("translate",[](const BinaryInput& b)->std::optional<BinaryInput>{auto copy=b;copy.bytes.push_back(4);return copy;});
    const BinaryInput input{"a.o",{1,2,3}};
    auto output=registry.filter("translate",input);
    check(output && output->bytes.size()==4 && input.bytes.size()==3,"filter copy");
    reject([&]{(void)registry.filter("translate",input,{5,5,6});});
    registry.add_filter("drop",[](const BinaryInput&)->std::optional<BinaryInput>{return {};});
    check(!registry.filter("drop",input),"explicit drop");
    struct Case{const char* lang;const char* script;const char* bad;};
    const Case cases[]={
        {"ccamr","return extens1bl('archlld.propose','keep',extens1bl('archlld.fact','entry'),'')","return extens1bl('archlld.propose','align','.text','3')"},
        {"lazuli","extens1bl('archlld.propose','keep',extens1bl('archlld.fact','entry'),'')","extens1bl('archlld.propose','align','.text','3')"},
        {"xtl","extens1bl archlld.propose keep [extens1bl archlld.fact entry] {}","extens1bl archlld.propose align .text 3"},
        {"mull","return extens1bl(\"archlld.propose\",\"keep\",extens1bl(\"archlld.fact\",\"entry\"),\"\");","return extens1bl(\"archlld.propose\",\"align\",\".text\",\"3\");"}
    };
    const char* catalogues[]={
        "local k=extens1bl('archlld.keys'); if not extens1bl('archlld.has',k[1]) then error('missing') end; return extens1bl('archlld.propose','keep',k[1],'')",
        "k=extens1bl('archlld.keys'); extens1bl('archlld.propose','keep',k[0],'')",
        "set k [extens1bl archlld.keys]; extens1bl archlld.propose keep [lindex $k 0] {}",
        R"(val k <- extens1bl("archlld.keys"); return extens1bl("archlld.propose","keep",k[0],"");)"
    };
    const char* conflicting[]={
        "extens1bl('archlld.propose','keep','.text',''); return extens1bl('archlld.propose','discard','.text','')",
        "extens1bl('archlld.propose','keep','.text',''); extens1bl('archlld.propose','discard','.text','')",
        "extens1bl archlld.propose keep .text {}; extens1bl archlld.propose discard .text {}",
        R"(extens1bl("archlld.propose","keep",".text",""); return extens1bl("archlld.propose","discard",".text","");)"
    };
    unsigned engines=0;std::size_t case_index=0;
    for(const auto& c:cases){
        const auto catalogue=catalogues[case_index];const auto conflict=conflicting[case_index++];
        if(!script_available(c.lang)){reject([&]{(void)run_script(c.lang,c.script,{{"entry","_start"}});});continue;}
        ++engines;auto out=run_script(c.lang,c.script,{{"entry","_start"}});
        check(out==ScriptPolicy{{Action::keep,"_start",""}},"script proposal");
        check(run_script(c.lang,catalogue,{{"b","2"},{"a","1"}})==ScriptPolicy{{Action::keep,"a",""}},"sorted fact catalogue");
        reject([&]{(void)run_script(c.lang,c.bad,{});});
        reject([&]{(void)run_script(c.lang,conflict,{});});
        reject([&]{(void)run_script(c.lang,c.script,{{"entry","_start"}},{5,1,1000});});
    }
    const char* tilly=R"(G:Declare(Program, type: CLI, specs: YAML){
 $schema: "CLISpecs.schema.json@v1"
 name: "Extension test"
};
Host:Call(name: "archlld.propose"){Host:Value{"keep"}; Host:Value{"_start"}; Host:Value{""};};)";
    if(script_available("tilly")) {
        ++engines;
        check(run_script("tilly",tilly,{})==ScriptPolicy{{Action::keep,"_start",""}},"Tilly proposal");
    } else reject([&]{(void)run_script("tilly",tilly,{});});
    std::cout<<checks<<" extension checks, "<<engines<<" real interpreters\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
