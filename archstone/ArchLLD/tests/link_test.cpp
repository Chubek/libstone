#include <archlld/link.hpp>
#include <archlld/pipeline.hpp>
#include <archbfo/archbfo.hpp>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#if defined(__unix__)
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
using namespace archlld;
using archbfo::require;
int main(int argc,char** argv) {
    try {
        require(argc==2,"pass ArchBFO formats directory");
        auto registry=archbfo::load_catalog(argv[1]);
#if defined(__unix__) && defined(__x86_64__)
        char temp[]="/tmp/archlld-link-XXXXXX";
        auto* raw=mkdtemp(temp);require(raw!=nullptr,"temporary directory");
        std::filesystem::path dir(raw);
        struct Cleanup {std::filesystem::path path;~Cleanup(){std::filesystem::remove_all(path);}} cleanup{dir};
        auto assemble=[&](std::string name,std::string source) {
            auto path=dir/(name+".s"),obj=dir/(name+".o");
            std::ofstream(path)<<source;
            require(std::system(("as --64 -o "+obj.string()+" "+path.string()).c_str())==0,"assembler fixture");
            return Input{name,archbfo::load_file(obj)};
        };
        auto start=assemble("start",R"(
.text
.globl _start
_start:
  call helper
  mov %eax,%edi
  mov $60,%eax
  syscall
.data
.quad weak_missing
.weak weak_missing
)");
        auto helper=assemble("helper",R"(
.text
.globl helper
helper:
  lea shared(%rip),%rax
  movl $42,(%rax)
  movl (%rax),%eax
  ret
.comm shared,8,8
)");
        auto unused=assemble("unused",".globl not_needed\n.text\nnot_needed: ret\n");
        auto archive=dir/"lib.a";
        require(std::system(("ar rcs "+archive.string()+" "+(dir/"helper.o").string()+" "+(dir/"unused.o").string()).c_str())==0,"archive fixture");
        auto result=link(registry,{start,{"lib.a",archbfo::load_file(archive)}});
        require(result.inputs.size()==2&&result.inputs[1].find("helper")!=std::string::npos,"archive extraction");
        require(result.dependencies.size()>=1,"missing dependency edge");
        require(result.entry>0&&!result.relocations.empty(),"missing link facts");
        require(std::any_of(result.symbols.begin(),result.symbols.end(),[](auto& sym){return sym.name=="shared"&&sym.common;}),"common not allocated");
        auto again=link(registry,{start,{"lib.a",archbfo::load_file(archive)}});
        require(result.image==again.image,"nondeterministic output");
        auto opts=profile_order(result,{},{{".text",100}});
        auto selected=speculate(registry,{start,{"lib.a",archbfo::load_file(archive)}},{opts,LinkOptions{}});
        require(selected.selected==0&&!selected.result.image.empty(),"speculative policy selection");
        Pipeline pipeline;
        pipeline.extensions().add_filter("identity",[](const ext::BinaryInput& x){return std::optional<ext::BinaryInput>(x);});
        pipeline.filter("identity");
        pipeline.transform([](const TransformContext& c){require(!c.preliminary.symbols.empty(),"missing LTO analysis");return c.inputs;});
        pipeline.extensions().add("profile",[](const ext::Facts& facts){require(facts.contains("symbol.helper"),"missing resolved symbol facts");return ext::ScriptPolicy{{ext::Action::align,".text","32"}};});
        pipeline.policy("profile");
        auto customized=pipeline.run(registry,{start,helper});
        require(std::all_of(customized.sections.begin(),customized.sections.end(),[](auto& x){return x.name!=".text"||x.address%32==0;}),"pipeline alignment");
        auto exe=dir/"run";
        archbfo::save_file(exe,result.image);
        require(chmod(exe.c_str(),0700)==0,"chmod fixture");
        int status=std::system(exe.c_str());require(WIFEXITED(status)&&WEXITSTATUS(status)==42,"linked executable returned wrong value");
        auto bad=[&](std::vector<Input> inputs,LinkOptions opts={}) {
            bool rejected=false;try{(void)link(registry,inputs,opts);}catch(const std::exception&){rejected=true;}
            require(rejected,"expected link rejection");
        };
        bad({start});bad({start,helper,helper});
        auto abs32=assemble("abs32",R"(
.text
.globl _start
_start: ret
.data
.long _start
)");
        LinkOptions high;high.base=0x100000000ULL;bad({abs32},high);
        auto gco=assemble("gc",R"(
.text
.globl _start
_start:
  mov $60,%eax
  xor %edi,%edi
  syscall
.section .text.dead,"ax"
dead: ret
.section .text.used,"ax"
used: ret
.data
.quad used
.section .text.exported,"ax"
.globl exported
exported: ret
)");
        LinkOptions gc;gc.gc_sections=true;
        auto collected=link(registry,{gco},gc);
        require(collected.discarded_sections.size()==1&&collected.discarded_sections[0].name==".text.dead",
                "GC failed local reachability/exports");
        gc.retain_sections={".text.dead"};
        gc.section_order={".text.dead",".text.exported"};
        gc.section_alignment[".text.dead"]=64;
        auto retained=link(registry,{gco},gc);
        require(retained.discarded_sections.empty(),"explicit GC root not retained");
        auto dead=std::find_if(retained.sections.begin(),retained.sections.end(),[](auto& s){return s.name==".text.dead";});
        auto exported=std::find_if(retained.sections.begin(),retained.sections.end(),[](auto& s){return s.name==".text.exported";});
        require(dead!=retained.sections.end()&&exported!=retained.sections.end()&&dead->address%64==0&&
                dead->address<exported->address,"explicit alignment/order not honored");
        LinkOptions reloc;reloc.relocatable=true;
        require(link(registry,{start},reloc).image==start.bytes,"relocatable exact pass-through");
        bad({start,helper},reloc);
        auto wx=assemble("wx",R"(
.section .unsafe,"awx"
.globl _start
_start: ret
)");
        bad({wx});
        (void)unused;
        std::cout<<"native ArchLLD link checks passed\n";
#else
        (void)registry;
        std::cout<<"native AMD64 fixture unavailable on this host\n";
#endif
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
