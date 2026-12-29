#pragma once
#include "CostProgram.hpp"
#include "GeneralWire.hpp"
#include <sstream>
namespace henpeck::algorithms::synthesis::general {
// Finite schedules contain ordinal tuples, independent of proof search.
// A native scheduler may reorder, omit or prioritize rows. A partial schedule
// can find checked candidates but cannot certify exhaustion or optimality.
using OrdinalTuple=std::vector<std::size_t>;
using Schedule=std::vector<OrdinalTuple>;
inline std::vector<std::vector<p::Term>> index_frontiers(const Plan& plan,p::Budget& b){
    std::vector<std::vector<p::Term>> tables;
    for(const auto& f:plan.frontiers()){
        b.tick(f.size());tables.emplace_back(f.begin(),f.end());
    }
    return tables;
}
inline std::vector<Candidate> resolve_schedule(const Plan& plan,const Schedule& schedule,p::Limits limits={}){
    p::Budget b(limits);auto tables=index_frontiers(plan,b);
    p::bounded(schedule.size()<=limits.nodes,"schedule row limit");
    std::vector<Candidate> result;std::size_t bytes=0;
    for(const auto& row:schedule){
        b.tick();p::require(row.size()==tables.size(),"schedule arity mismatch");
        Candidate candidate;
        for(std::size_t i=0;i<row.size();++i){
            b.tick();p::require(row[i]<tables[i].size(),"schedule ordinal out of range");
            const auto& term=tables[i][row[i]];
            p::bounded(term.key().size()<=limits.bytes-bytes,"schedule byte limit");bytes+=term.key().size();
            candidate.push_back(term);
        }
        result.push_back(std::move(candidate));
    }
    return result;
}
template<class CostModel=Cost>
inline Schedule compile_schedule(const Plan& plan,const CostModel& cost={},Order order=Order::Cost,p::Limits limits={}){
    p::Budget b(limits);auto tables=index_frontiers(plan,b);
    using Value=decltype(cost(std::declval<const Candidate&>(),b));
    std::vector<std::pair<OrdinalTuple,Value>> rows;
    OrdinalTuple row;Candidate candidate;std::size_t row_bytes=0;
    auto visit=[&](auto&& self,std::size_t i)->void{
        b.tick();b.depth(i+1);
        if(i==tables.size()){
            p::bounded(rows.size()<limits.nodes,"schedule row limit");
            const auto payload=row.size()*sizeof(std::size_t)+sizeof(OrdinalTuple);
            p::bounded(payload<=limits.bytes-row_bytes,"schedule storage limit");row_bytes+=payload;
            rows.emplace_back(row,cost(candidate,b));return;
        }
        for(std::size_t j=0;j<tables[i].size();++j){
            row.push_back(j);candidate.push_back(tables[i][j]);self(self,i+1);candidate.pop_back();row.pop_back();
        }
    };
    visit(visit,0);
    if(order==Order::Cost)std::sort(rows.begin(),rows.end(),[](const auto& a,const auto& z){
        if(a.second<z.second)return true;
        if(z.second<a.second)return false;
        return a.first<z.first;
    });
    Schedule schedule;schedule.reserve(rows.size());
    for(auto& row_:rows)schedule.push_back(std::move(row_.first));
    return schedule;
}
template<class CostModel=Cost>
inline Outcome run_schedule(const Plan& plan,const Problem& q,const Schedule& schedule,const CostModel& cost={},
                            const Strategy& strategy={},const p::Policy& policy={},p::Limits limits={}){
    try{
        auto candidates=resolve_schedule(plan,schedule,limits);
        return solve(plan,q,cost,strategy,policy,limits,&candidates);
    }catch(const p::Error& e){return {{e.status(),e.what(),{}},{}};}
    catch(const std::bad_alloc&){return {{p::Status::ResourceLimit,"allocation failure",{}},{}};}
}
// Emit native C++ source with a compiled ordinal schedule. The plan factory
// validates the source grammar once; generated search does not enumerate
// or sort the tuple product at query time. The verifier still checks every
// returned proof and independently reconstructs stronger replay claims.
inline std::string emit_native(const Plan& plan,const Schedule& schedule,const CostProgram& cost,
                               const std::string& name,p::Limits limits={}){
    (void)resolve_schedule(plan,schedule,limits);
    auto out=emit_cpp(plan,name,limits);
    auto wire=serialize_cost(cost,limits);
    out+="\n#include <Algorithms/Synthesis/NativeSearch.hpp>\nnamespace hp_synth_"+name+" {\n";
    out+="inline const henpeck::algorithms::synthesis::general::Schedule& schedule(){\n"
         "    static const henpeck::algorithms::synthesis::general::Schedule value={\n";
    for(const auto& row:schedule){
        out+="        {";for(auto i:row)out+=std::to_string(i)+",";
        out+="},\n";p::wire::check_size(out,limits);
    }
    out+="    };return value;\n}\n";
    out+="inline const henpeck::algorithms::synthesis::general::CostProgram& cost_model(){\n"
         "    static const char data[]=\n";
    const char* hex="0123456789abcdef";
    p::bounded(wire.size()<=limits.bytes/5,"generated cost source limit");
    for(std::size_t i=0;i<wire.size();++i){
        if(i%32==0)out+="    \"";
        auto c=static_cast<unsigned char>(wire[i]);out+="\\x";out+=hex[c>>4];out+=hex[c&15];
        if(i%32==31||i+1==wire.size())out+="\"\n";
    }
    out+="    ;\n    static const auto value=henpeck::algorithms::synthesis::general::deserialize_cost(std::string_view(data,sizeof(data)-1));return value;\n}\n";
    out+="inline auto synthesize(const henpeck::algorithms::synthesis::general::Problem& q,"
         "const henpeck::algorithms::synthesis::general::Strategy& s={},"
         "const Firestone::proof::Policy& p={},Firestone::proof::Limits l={}){\n"
         "    return henpeck::algorithms::synthesis::general::run_schedule(plan(),q,schedule(),cost_model(),s,p,l);\n}\n}\n";
    p::wire::check_size(out,limits);return out;
}
inline std::string emit_native(const Plan& plan,const CostProgram& cost,const std::string& name,p::Limits limits={}){
    return emit_native(plan,compile_schedule(plan,cost,Order::Cost,limits),cost,name,limits);
}
}
