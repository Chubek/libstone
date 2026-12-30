#pragma once
#include <shiba30/pipeline.hpp>
#if __has_include(<wetstone/integration/Shiba30.hpp>)
#include <wetstone/integration/Shiba30.hpp>
#else
#include "../../../../../wetstone/integration/Shiba30.hpp"
#endif
#include <sstream>
namespace shiba30::frontend {
// Analysis-only, opt-in stage. The stage writes a diagnostic payload for
// each function and never rewrites the AST or claims a source-level proof.
// Unsupported CFG forms are explicitly recorded and other functions proceed.
inline Stage wetstone_stage(std::size_t budget=100000){
    return Stage("wetstone-analysis",artifact_level::analyzed,[budget](sh_context* c){
        return shiba30::detail::protect(c,[&]{
            syntax_snapshot snapshot{translation(c)};
            std::ostringstream out;
            auto functions=snapshot.functions();
            std::size_t per=functions.empty()?budget:budget/functions.size();
            for(auto id:functions){
                out<<"function "<<id<<"\n";
                try{
                    auto graph=build_cfg(snapshot,id);
                    auto report=::wetstone::integration::shiba::analyze(graph,"function_"+std::to_string(id),per);
                    for(const auto& [name,e]:report.results)
                        out<<name<<": "<<(e.complete?"complete":"incomplete")<<" ("<<e.explanation<<")\n";
                    if(report.facts.values.contains("cfg")){
                        const auto& db=report.facts.get<::wetstone::query::Database>("cfg");
                        if(auto edges=db.find("edge");edges!=db.end())
                            for(const auto& edge:edges->second)out<<"edge "<<edge[0]<<' '<<edge[1]<<'\n';
                    }
                    if(report.facts.values.contains("reachability")){
                        const auto& facts=report.facts.get<::wetstone::query::Result>("reachability").facts;
                        if(auto reachable=facts.find("reachable");reachable!=facts.end())
                            for(const auto& pair:reachable->second)out<<"reachable "<<pair[0]<<' '<<pair[1]<<'\n';
                    }
                }catch(const shiba30::error& ex){out<<"incomplete: "<<ex.what()<<"\n";}
                 catch(const std::invalid_argument& ex){out<<"incomplete: "<<ex.what()<<"\n";}
            }
            write_stage_payload(c,out.str());
        });
    });
}
inline pipeline_plan& enable_wetstone(pipeline_plan& plan,std::size_t budget=100000){
    return plan.add(wetstone_stage(budget)).after("analyze","wetstone-analysis");
}
}
