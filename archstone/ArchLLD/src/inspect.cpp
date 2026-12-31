#include "abi_internal.hpp"
#include <archlld/loader.hpp>
using namespace archlld;
using namespace archlld::detail;
static std::string entity_key(const archbfo::Entity& e){
    return e.table+":"+std::to_string(e.row)+":"+std::string(e.text("name"));
}
extern "C" int archlld_inspect(archlld_context* c,const archlld_input* i,const char* format,archlld_result** out){
    return result(c,out,[&](archlld_result& r){
        if(!i)throw std::runtime_error("missing input");
        auto object=c->registry.open(input(*i),format?format:"");
        DependencyGraph g;g.vertex("object");
        std::ostringstream s;s<<"{\"format\":"<<quote(object.format->name)<<",\"bits\":"<<object.format->bits<<",\"metadata\":{";
        bool comma=false;
        for(auto&[k,v]:object.metadata){if(comma)s<<',';comma=true;s<<quote(k)<<':'<<v;}
        s<<"},\"entities\":[";comma=false;
        for(auto& e:object.entities){
            auto key=entity_key(e);g.vertex(key);g.edge("object",key,"contains");
            if(comma)s<<',';comma=true;s<<"{\"id\":"<<quote(key)<<",\"role\":"<<unsigned(e.role)<<",\"table\":"<<quote(e.table)<<",\"row\":"<<e.row<<",\"parent\":"<<e.parent<<",\"integers\":{";
            bool sep=false;for(auto&[k,v]:e.integers){if(sep)s<<',';sep=true;s<<quote(k)<<':'<<v;}s<<"},\"strings\":{";
            sep=false;for(auto&[k,v]:e.strings){if(sep)s<<',';sep=true;s<<quote(k)<<':'<<quote(v);}s<<"}}";
            if(e.role==archbfo::Role::relocation){
                auto target="section-index:"+std::to_string(e.get("section"));
                auto sym="symbol-index:"+std::to_string(e.get("symbol_table"))+":"+std::to_string(e.get("symbol"));
                g.edge(key,target,"relocates");g.edge(key,sym,"references");
            }
            if(e.role==archbfo::Role::symbol)g.edge("symbol-index:"+std::to_string(e.get("symbol_table"))+":"+std::to_string(e.get("index")),key,"describes");
            if(e.role==archbfo::Role::section)g.edge("section-index:"+std::to_string(e.get("index")),key,"describes");
        }
        s<<"],\"exports\":[";comma=false;
        if(object.format->name=="pe32"||object.format->name=="pe64"){
            for(auto& e:loader::pe_exports(object)){if(comma)s<<',';comma=true;s<<"{\"name\":"<<quote(e.name)<<",\"ordinal\":"<<e.ordinal<<",\"rva\":"<<e.rva<<",\"forwarder\":"<<quote(e.forwarder)<<"}";g.edge("object","export:"+std::to_string(e.ordinal)+":"+e.name,"exports");}
        }
        s<<"],\"graph_sccs\":"<<g.components().size()<<"}";r.report=s.str();graph(r,g);
    });
}
