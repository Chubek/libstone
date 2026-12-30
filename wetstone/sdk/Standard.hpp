#pragma once
#include "Analysis.hpp"
#include "../heap-analysis/Lifetime.hpp"
#include "../resource-analysis/Bounds.hpp"
#include "../verification/AssertionChecker.hpp"
#include "../verification/ArithmeticSafety.hpp"
#include "../queries/Datalog.hpp"
namespace wetstone::sdk {
inline Registry standard_registry(){
    Registry r;
    r.add({"cfg",{},[](Context& c){
        query::Database db;
        for(const auto& b:c.function.body.blocks){
            if(!c.spend())return Evidence{Status::Unknown,{},"budget exhausted",false};
            db["block"].insert({std::to_string(b.id)});
            for(auto s:c.function.body.successors(b.id))db["edge"].insert({std::to_string(b.id),std::to_string(s)});
        }
        for(const auto& [site,m]:c.function.metadata)if(m.exceptional_target){
            if(!c.spend())return Evidence{Status::Unknown,{},"budget exhausted",false};
            db["edge"].insert({std::to_string(site.block),std::to_string(*m.exceptional_target)});
        }
        c.facts.put("cfg",std::move(db));return Evidence{Status::Unknown,{},"CFG facts extracted",true};
    }});
    r.add({"reachability",{"cfg"},[](Context& c){
        if(!c.facts.values.contains("cfg"))return Evidence{Status::Unknown,{},"CFG unavailable",false};
        auto n=c.remaining;c.remaining=0;
        auto out=query::evaluate(c.facts.get<query::Database>("cfg"),{
            {{"reachable",{"?a","?b"}},{{"edge",{"?a","?b"}}}},
            {{"reachable",{"?a","?c"}},{{"reachable",{"?a","?b"}},{"edge",{"?b","?c"}}}}
        },n);
        auto complete=out.complete;c.facts.put("reachability",std::move(out));
        return Evidence{Status::Unknown,{},"graph reachability",complete};
    }});
    r.add({"lifetime",{},[](Context& c){
        for(const auto& [site,m]:c.function.metadata)
            if(m.exceptional_target||m.atomic!=semantic::Ordering::None)return Evidence{Status::Unknown,{},"exceptional/atomic lifetime semantics unsupported",false};
        auto n=c.remaining;c.remaining=0;auto out=heap::analyze(c.function.body,n);
        auto complete=out.complete&&!out.unknown;c.facts.put("lifetime",std::move(out));
        return Evidence{Status::Unknown,{"allocation site abstraction"},"possible lifetime violations",complete};
    }});
    r.add({"resources",{},[](Context& c){
        for(const auto& [site,m]:c.function.metadata)if(m.exceptional_target)
            return Evidence{Status::Unknown,{},"exceptional path cost unsupported",false};
        if(!c.spend(c.function.body.blocks.size()))return Evidence{Status::Unknown,{},"budget exhausted",false};
        auto out=resource::instruction_count(c.function.body);bool complete=bool(out.maximum);
        c.facts.put("resources",std::move(out));
        return Evidence{Status::Unknown,{"unit IR instruction cost"},"instruction count bound",complete};
    }});
    r.add({"assertions",{},[](Context& c){
        if(!semantic::legacy_compatible(c.function))return Evidence{Status::Unknown,{},"unsupported typed semantics",false};
        auto n=c.remaining;c.remaining=0;auto out=verification::check_assertions(c.function.body,n);
        auto complete=out.complete;c.facts.put("assertions",std::move(out));
        return Evidence{Status::Unknown,{"legacy interval semantics"},"assertion diagnostics; no proof certificate",complete};
    }});
    return r;
}
}
