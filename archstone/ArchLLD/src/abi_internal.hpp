#pragma once
#include <archlld/archlld.h>
#include <archbfo/archbfo.hpp>
#include <archlld/graph.hpp>
#include <string>
#include <string_view>
#include <iomanip>
#include <sstream>
#include <memory>
struct archlld_context {archbfo::Registry registry; std::string error;};
struct archlld_result {
    archbfo::Bytes bytes,gbin;
    std::string report,proofs,dot;
};
namespace archlld::detail {
inline std::string quote(std::string_view s){
    std::string r="\""; const char* digits="0123456789abcdef";
    for(unsigned char c:s){if(c=='"'||c=='\\'){r+='\\';r+=char(c);}
        else if(c<32||c>=127){r+="\\u00";r+=digits[c>>4];r+=digits[c&15];}
        else r+=char(c);}
    return r+'"';
}
inline archbfo::Bytes input(const archlld_input& i){
    if(!i.name||!*i.name||(!i.data&&i.size)||i.size>archbfo::Limits{}.file)
        throw std::runtime_error("invalid input");
    return i.size?archbfo::Bytes(i.data,i.data+i.size):archbfo::Bytes{};
}
inline void graph(archlld_result& r,const DependencyGraph& g){r.dot=g.dot();r.gbin=g.gbin();}
template<class F> int invoke(archlld_context* c,F f)noexcept{
    if(!c)return -1;
    try{c->error.clear();f();return 0;}
    catch(const std::exception& e){try{c->error=e.what();}catch(...){}return -1;}
    catch(...){try{c->error="unhandled exception";}catch(...){}return -1;}
}
template<class F> int result(archlld_context* c,archlld_result** out,F f) noexcept{
    if(out)*out=nullptr;
    return invoke(c,[&]{if(!out)throw std::runtime_error("missing output");auto r=std::make_unique<archlld_result>();f(*r);*out=r.release();});
}
}
