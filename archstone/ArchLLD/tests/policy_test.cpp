#include <archlld/policy.hpp>
#include <archbfo/archbfo.hpp>
#include <stdexcept>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <cstdlib>
#if defined(__linux__) && defined(__x86_64__)
#include <unistd.h>
#endif
using namespace archlld;
int main(int argc,char** argv){
    LinkResult l;l.sections.push_back({"one.o",".text.hot",1,4096,0,9,16,5});l.sections.push_back({"two.o",".text.cold",2,4128,32,1,16,5});
    auto rules="(policies (rule (section ?name ?module ?size ?flags) (when ge ?size 8) (align ?name 32)) (rule (section .text.cold ?module ?size ?flags) (order .text.cold 1)))";
    auto p=rewrite_policy(l,rules);
    if(p.size()!=2||p[0].target!=".text.hot"||p[1].target!=".text.cold")throw std::runtime_error("graph rewrite mismatch");
    bool rejected=false;try{(void)rewrite_policy(l,"(policies (rule (section ?a ?b ?c ?d) (discard ?unbound)))");}catch(...){rejected=true;}
    if(!rejected)throw std::runtime_error("accepted unbound rule");
#if defined(__linux__) && defined(__x86_64__)
    if(argc!=2)throw std::runtime_error("pass ArchBFO formats directory");
    char tmp[]="/tmp/archlld-policy-XXXXXX";
    auto dir=mkdtemp(tmp);if(!dir)throw std::runtime_error("mkdtemp");
    struct Cleanup {std::filesystem::path p;~Cleanup(){std::filesystem::remove_all(p);}} cleanup{dir};
    auto assemble=[&](const std::string& name,const char* source){
        auto s=cleanup.p/(name+".s"),o=cleanup.p/(name+".o");
        std::ofstream(s)<<source;
        if(std::system(("as --64 -o "+o.string()+" "+s.string()).c_str())!=0)throw std::runtime_error("assembler fixture");
        // Recent binutils add an allocated property note that this linker does not accept.
        if(std::system(("objcopy --remove-section=.note.gnu.property "+o.string()).c_str())!=0)throw std::runtime_error("objcopy fixture");
        return Input{name,archbfo::load_file(o)};
    };
    auto a=assemble("a",".text\n.globl _start\n_start: call helper\nret\n");
    auto b=assemble("b",".text\n.globl helper\nhelper: ret\n");
    auto registry=archbfo::load_catalog(argv[1]);
    auto all=ext::parse_ld("SECTIONS { .text : { *(.text) } }");
    (void)unix_link(registry,{a,b},{},all);
    for(auto script:{"SECTIONS { .text : { a(.text) } }",
                     "SECTIONS { /DISCARD/ : { a(.text) } }",
                     "SECTIONS { .text : { KEEP(a(.text)) } }"}){
        rejected=false;
        try{(void)unix_link(registry,{a,b},{},ext::parse_ld(script));}
        catch(const std::exception& e){rejected=std::string(e.what()).find("distinguishes same-name")!=std::string::npos;}
        if(!rejected)throw std::runtime_error("accepted partial same-name LD selector");
    }
#else
    (void)argc;(void)argv;
#endif
    std::cout<<"checked graph pattern-actions passed\n";
}
