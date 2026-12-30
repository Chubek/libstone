#pragma once
#include "Standard.hpp"
#include "../semantic-ir/TypedWire.hpp"
#include <sstream>
namespace wetstone::sdk {
inline std::pair<std::string,bool> analyze_report(const semantic::Function& f,std::size_t budget=100000){
    auto report=standard_registry().analyze(f,{"resources","cfg","reachability","lifetime","assertions"},budget);
    std::ostringstream s;
    for(const auto& [n,e]:report.results)s<<n<<": "<<(e.complete?"complete":"incomplete")<<" ("<<e.explanation<<")\n";
    if(report.facts.values.contains("resources")){
        const auto& b=report.facts.get<resource::Bound>("resources");
        if(b.maximum)s<<"instruction bound: "<<*b.maximum<<'\n';
    }
    if(report.facts.values.contains("lifetime"))
        for(const auto& finding:report.facts.get<heap::Result>("lifetime").findings)
            s<<"block "<<finding.block<<" instruction "<<finding.index<<": "<<finding.message<<'\n';
    if(report.facts.values.contains("assertions")){
        const auto& a=report.facts.get<verification::AssertionReport>("assertions");
        s<<"assertion warnings: "<<a.definite_failures.size()+a.possible_failures.size()<<'\n';
    }
    bool complete=true;for(const auto& [n,e]:report.results)complete&=e.complete;
    return {s.str(),complete};
}
inline std::string analyze_text(std::istream& in,std::size_t budget=100000){
    return analyze_report(semantic::read_any(in),budget).first;
}
}
