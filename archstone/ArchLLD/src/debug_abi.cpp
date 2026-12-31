#include "abi_internal.hpp"
#include <archlld/debug.hpp>
#include <archlld/embedding.h>
using namespace archlld;
using namespace archlld::detail;
namespace {
void range(std::ostream& o,const SourceRange& r){
    o<<"{\"begin\":"<<r.begin<<",\"end\":"<<r.end<<",\"file\":"<<quote(r.file)<<",\"directory\":"<<quote(r.directory)
     <<",\"line\":"<<r.line<<",\"column\":"<<r.column<<",\"discriminator\":"<<r.discriminator<<",\"statement\":"<<(r.statement?"true":"false")<<"}";
}
}
extern "C" int archlld_debug_report(archlld_context* c,const archlld_input* i,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!i)throw std::runtime_error("missing debug image");
        auto data=input(*i);auto d=inspect_debug(data);
        std::ostringstream s;s<<"{\"provider\":\"Yellowstone/qdwarf\",\"units\":[";bool comma=false;
        for(auto& u:d.units){if(comma)s<<',';comma=true;s<<"{\"section\":"<<quote(u.section)<<",\"offset\":"<<u.offset<<",\"length\":"<<u.length<<",\"abbrev_offset\":"<<u.abbrev_offset<<",\"version\":"<<u.version<<",\"address_size\":"<<unsigned(u.address_size)<<"}";}
        s<<"],\"lines\":[";comma=false;for(auto& x:d.lines){if(comma)s<<',';comma=true;range(s,x);}s<<"]}";r.report=s.str();
    });
}
extern "C" int archlld_debug_source(archlld_context* c,const archlld_input* i,uint64_t address,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!i)throw std::runtime_error("missing debug image");
        auto data=input(*i);auto source=lookup_source(inspect_debug(data),address);
        std::ostringstream s;if(source)range(s,*source);else s<<"null";r.report=s.str();
    });
}
