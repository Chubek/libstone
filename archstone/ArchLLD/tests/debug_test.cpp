#include <archlld/debug.hpp>
#include <archbfo/archbfo.hpp>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#if defined(__unix__)
#include <unistd.h>
#endif
using namespace archlld;
using archbfo::require;
int main(int argc,char** argv)try{
    require(argc==2,"pass ArchBFO formats directory");
    if(!debug_available()){try{(void)inspect_debug({});}catch(const std::exception&){return 0;}return 1;}
#if defined(__linux__) && defined(__x86_64__)
    char name[]="/tmp/archlld-debug-XXXXXX";auto* raw=mkdtemp(name);require(raw,"temporary directory");std::filesystem::path dir(raw);
    struct Cleanup{std::filesystem::path p;~Cleanup(){std::filesystem::remove_all(p);}} cleanup{dir};
    auto compile=[&](std::string stem,std::string source,int version){auto c=dir/(stem+".c"),o=dir/(stem+".o");std::ofstream(c)<<source;
        auto cmd="cc -c -g -gdwarf-"+std::to_string(version)+" -O0 -ffreestanding -fno-stack-protector -fno-pic -fno-asynchronous-unwind-tables -Wa,--compress-debug-sections=none -Wa,-mx86-used-note=no -o "+o.string()+" "+c.string();require(std::system(cmd.c_str())==0,"gcc DWARF fixture compile");return Input{stem,archbfo::load_file(o)};};
    auto registry=archbfo::load_catalog(argv[1]);
    // Even an object without any debug relocations is not a linked image.
    auto bare=dir/"bare.c",bare_object=dir/"bare.o";
    std::ofstream(bare)<<"int x;\n";
    require(std::system(("cc -c -g0 -o "+bare_object.string()+" "+bare.string()).c_str())==0,"compile bare object");
    bool rejected=false;
    try{(void)inspect_debug(archbfo::load_file(bare_object));}catch(const std::exception& e){rejected=std::string(e.what()).find("ET_REL")!=std::string::npos;}
    require(rejected,"reject relocatable ELF without debug relocations");
    for(int version:{4,5}){
      auto a=compile("a","extern int helper(int);\n#line 101 \"fixture_a.c\"\nvoid _start(void) { helper(4); for (;;) {} }\n",version);
      auto b=compile("b","#line 203 \"fixture_b.c\"\nint helper(int n) { return n+7; }\n",version);
      auto image=link(registry,{a,b});auto report=inspect_debug(image.image);require(report.units.size()==2,"two compilation units");
      auto object=registry.open(a.bytes);
      LinkResult dummy;LinkOptions options;rejected=false;
      try{preserve_debug(registry,{{"valid",&object},{"missing",nullptr}},dummy,options);}catch(const std::exception& e){rejected=std::string(e.what()).find("missing debug input")!=std::string::npos;}
      require(rejected,"validate every debug input before use");
      require(!report.lines.empty(),"decoded line ranges");
      for(auto pair:{std::pair{"_start",101u},std::pair{"helper",203u}}){auto i=std::find_if(image.symbols.begin(),image.symbols.end(),[&](auto& s){return s.name==pair.first;});require(i!=image.symbols.end(),"linked function symbol");auto row=lookup_source(report,i->address);require(row&&row->line==pair.second,"mapped source line");
        require(row->file.ends_with(pair.second==101?"fixture_a.c":"fixture_b.c"),"rebased source filename");
        auto path=dir/"linked";archbfo::save_file(path,image.image);auto answer=dir/"addr2line.txt";std::string cmd;
        // addr2line parses addresses as hexadecimal by default; supply an explicit hex address.
        std::ostringstream hex;hex<<std::hex<<i->address;cmd="addr2line -e "+path.string()+" 0x"+hex.str()+" > "+answer.string();require(std::system(cmd.c_str())==0,"addr2line execution");std::ifstream io(answer);std::string external;std::getline(io,external);require(external.find(std::string(pair.second==101?"fixture_a.c":"fixture_b.c")+":"+std::to_string(pair.second))!=std::string::npos,"external addr2line comparison");
      }
      require(!lookup_source(report,0),"no mapping at zero");require(!lookup_source(report,UINT64_MAX),"no mapping beyond image");
      LinkOptions strip;strip.preserve_debug=false;auto stripped=link(registry,{a,b},strip);auto plain=inspect_debug(stripped.image);require(plain.lines.empty()&&plain.units.empty(),"explicit debug stripping");
      require(stripped.entry==image.entry&&stripped.segments.size()==image.segments.size(),"debug does not change allocated layout");
    }
#endif
    std::cout<<"Yellowstone DWARF mappings passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
