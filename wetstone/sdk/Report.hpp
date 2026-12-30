#pragma once
#include "Standard.hpp"
#include "../semantic-ir/Wire.hpp"
#include <sstream>
namespace wetstone::sdk {
inline std::string analyze_text(std::istream& in,std::size_t budget=100000){
    auto f=semantic::lift(semantic::read(in));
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
    return s.str();
}
}
