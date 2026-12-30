#pragma once
#include "../sdk/Standard.hpp"
#include "../semantic-ir/MemorySSA.hpp"
namespace wetstone::integration {
// Foreign compiler adapters supply an explicit conversion and declare
// whether its semantics are preserved. No unsupported opcode is certified.
struct ImportedFunction {semantic::Function function;std::vector<std::string> assumptions;bool exact=false;};
template<class Foreign,class Importer>
sdk::Report analyze_foreign(const Foreign& foreign,Importer convert,const std::vector<std::string>& passes,std::size_t budget=100000){
    ImportedFunction imported=convert(foreign);
    auto report=sdk::standard_registry().analyze(imported.function,passes,budget);
    for(auto& [n,e]:report.results){
        e.assumptions.insert(e.assumptions.end(),imported.assumptions.begin(),imported.assumptions.end());
        if(!imported.exact){e.complete=false;e.status=sdk::Status::Unknown;e.assumptions.push_back("foreign conversion may approximate semantics");}
    }return report;
}
}
