#include <archlld/link.hpp>
#include <archlld/session.hpp>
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
#if defined(__linux__) && defined(__x86_64__)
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
        // A persistent cache across independent store openings. Same-size code
        // change preserves layout, invalidates the edited object/fragment, and
        // reuses the caller's parsed metadata and already relocated code.
        SessionStore db(dir/"cache");
        auto cached=[&](const std::vector<Input>& objects) {
            SessionStore reopened(dir/"cache");auto before=reopened.head("main"),next=before;
            LinkCache cache;
            cache.load=[&](std::string_view key)->std::optional<Bytes>{
                auto i=before.outputs.find(std::string(key));if(i==before.outputs.end())return std::nullopt;
                auto payload=reopened.get(i->second.artifact);return Bytes(payload.begin(),payload.end());
            };
            cache.save=[&](std::string_view key,const Bytes& data){
                next.outputs[std::string(key)]={reopened.put(archbfo::as_text(data)),{}};
            };
            auto image=incremental_link(registry,objects,{},cache);
            reopened.commit("main",before.revision,next);return image;
        };
        auto old_image=cached({start,helper});require(old_image.cache.parsed_misses==2,"initial parsed cache miss");
        auto changed_helper=assemble("helper2",R"(
.text
.globl helper
helper:
  lea shared(%rip),%rax
  movl $43,(%rax)
  movl (%rax),%eax
  ret
.comm shared,8,8
)");
        changed_helper.name=helper.name;
        auto increment=cached({start,changed_helper});
        auto fresh=link(registry,{start,changed_helper});
        require(increment.image==fresh.image&&old_image.image!=fresh.image,"incremental bytes differ from fresh");
        require(increment.cache.parsed_hits==1&&increment.cache.parsed_misses==1,"parsed-object reuse not observed");
        require(increment.cache.fragment_hits>0&&increment.cache.fragment_misses>0,"relocated-fragment reuse not observed");
        require(increment.entry==old_image.entry&&increment.sections.size()==old_image.sections.size(),"same-size edit changed layout");
        for(size_t i=0;i<increment.sections.size();++i)
            require(increment.sections[i].address==old_image.sections[i].address,"same-size placement instability");
        auto shifted_helper=assemble("helper3",R"(
.text
.globl helper
.space 17
helper:
  mov $44,%eax
  ret
.comm shared,8,8
)");
        shifted_helper.name=helper.name;
        auto shifted=cached({start,shifted_helper});auto shifted_fresh=link(registry,{start,shifted_helper});
        require(shifted.image==shifted_fresh.image&&shifted.cache.parsed_hits==1,"symbol move invalidation failed");
        require(shifted.cache.fragment_misses>=2,"caller relocation fragment was not invalidated");
        auto unused=assemble("unused",".globl not_needed\n.text\nnot_needed: ret\n");
        auto archive=dir/"lib.a";
        require(std::system(("ar rcs "+archive.string()+" "+(dir/"helper.o").string()+" "+(dir/"unused.o").string()).c_str())==0,"archive fixture");
        auto first_archive=cached({start,{"lib.a",archbfo::load_file(archive)}});
        auto archive2=dir/"lib2.a";
        require(std::system(("ar rcs "+archive2.string()+" "+(dir/"helper2.o").string()+" "+(dir/"unused.o").string()).c_str())==0,"changed archive fixture");
        auto revised_archive=std::vector<Input>{start,{"lib.a",archbfo::load_file(archive2)}};
        auto archive_hit=cached(revised_archive);
        require(archive_hit.image==link(registry,revised_archive).image&&archive_hit.image!=first_archive.image,"archive member change mismatch");
        // The archive container must be reparsed; the unchanged unused member
        // and caller are independently reusable, even though extraction is redone.
        require(archive_hit.cache.parsed_hits>=2&&archive_hit.cache.parsed_misses>=1,"unchanged archive member parse not reused");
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
        // Explicit fixture works whether or not the assembler appends its own
        // used-note. Narrow sh_size to the explicitly defined first note.
        auto note=assemble("used-note",R"(
.text
.globl _start
_start: ret
.section .note.gnu.property,"a",@note
.p2align 3
.long 4,32,5
.asciz "GNU"
.long 0xc0010002,4,1,0
.long 0xc0010001,4,1,0
)");
        auto parsed=registry.open(note.bytes,"elf64le");
        const archbfo::Entity* property=nullptr;
        for(auto* s:parsed.select(archbfo::Role::section))
            if(s->text("name")==".note.gnu.property")property=s;
        require(property,"missing GNU property fixture");
        auto off=property->get("offset"), index=property->get("index");
        auto shoff=archbfo::read(note.bytes,40,8,archbfo::Endian::little);
        archbfo::put(note.bytes,shoff+index*64+32,8,48,archbfo::Endian::little);
        auto valid_note=link(registry,{note});
        require(std::any_of(valid_note.sections.begin(),valid_note.sections.end(),
                            [](auto& s){return s.name==".note.gnu.property"&&s.size==48;}),
                "informational note not retained");
        std::map<std::string,Bytes,std::less<>> note_cache;
        LinkCache callbacks;
        callbacks.load=[&](std::string_view key)->std::optional<Bytes>{
            auto it=note_cache.find(key);
            return it==note_cache.end()?std::nullopt:std::optional<Bytes>(it->second);
        };
        callbacks.save=[&](std::string_view key,const Bytes& value){note_cache[std::string(key)]=value;};
        (void)incremental_link(registry,{note},{},callbacks);
        auto cached_note=incremental_link(registry,{note},{},callbacks);
        require(cached_note.image==valid_note.image&&cached_note.cache.parsed_hits==1,
                "cached informational note link mismatch");
        auto mutate=[&](U relative,unsigned width,U value) {
            auto input=note;
            archbfo::put(input.bytes,off+relative,width,value,archbfo::Endian::little);
            bad({input});
        };
        mutate(0,4,3);                    // bad owner size
        mutate(12,4,0);                   // wrong owner
        mutate(4,4,16);                   // descriptor length mismatch
        mutate(16,4,0xc0000002);          // FEATURE_1_AND (IBT/SHSTK)
        mutate(16,4,0xc0008002);          // ISA_1_NEEDED
        mutate(20,4,8);                   // wrong property length
        mutate(28,4,1);                   // nonzero padding
        mutate(32,4,0xc0010002);          // duplicate property
        auto wrong_type=note;
        archbfo::put(wrong_type.bytes,shoff+index*64+4,4,1,archbfo::Endian::little);
        bad({wrong_type});
        auto wrong_flags=note;
        archbfo::put(wrong_flags.bytes,shoff+index*64+8,8,3,archbfo::Endian::little);
        bad({wrong_flags});
        auto relocated_note=assemble("relocated-note",R"(
.text
.globl _start
_start: ret
.section .note.gnu.property,"a",@note
.p2align 3
.long 4,32,5
.asciz "GNU"
.long 0xc0010002,4,1,0
.long 0xc0010001,4,1,0
.reloc 16,R_X86_64_64,_start
)");
        auto relparsed=registry.open(relocated_note.bytes,"elf64le");
        for(auto* s:relparsed.select(archbfo::Role::section))
            if(s->text("name")==".note.gnu.property") {
                auto head=archbfo::read(relocated_note.bytes,40,8,archbfo::Endian::little);
                archbfo::put(relocated_note.bytes,head+s->get("index")*64+32,8,48,archbfo::Endian::little);
            }
        bad({relocated_note});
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
