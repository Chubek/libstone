#pragma once
#include "CTLHOL.hpp"
#include <libproof/Serialization.hpp>
namespace henpeck::algorithms::model_checking {
namespace temporal_wire {
inline void number(std::string& out,std::size_t n,fp::Budget& b){
    b.tick();fp::wire::num(out,n);fp::wire::check_size(out,b.limits());
}
inline void string(std::string& out,const std::string& v,fp::Budget& b){
    b.tick();fp::wire::check_size(out,b.limits());fp::bounded(v.size()<=b.limits().bytes-out.size(),"temporal wire byte limit");
    fp::field(out,v);fp::wire::check_size(out,b.limits());
}
template<class Range> inline void indices(std::string& out,const Range& xs,fp::Budget& b){
    fp::bounded(xs.size()<=b.limits().nodes,"temporal wire index limit");
    number(out,xs.size(),b);for(auto x:xs)number(out,x,b);
}
inline std::string graph_identity(const Kripke& g,fp::Budget& b){
    g.validate(b);std::string out;
    number(out,g.successors.size(),b);
    for(const auto& row:g.successors)indices(out,row,b);
    indices(out,g.initial,b);
    number(out,g.labels.size(),b);
    for(const auto& label:g.labels){string(out,label.first,b);indices(out,label.second,b);}
    return out;
}
inline void formula(std::string& out,const CTL& q,fp::Budget& b,std::size_t depth){
    b.depth(depth);fp::require(q.args().size()==ctl_detail::arity(q.kind()),"invalid CTL arity");
    number(out,static_cast<std::size_t>(q.kind()),b);string(out,q.name(),b);
    for(const auto& sub:q.args())formula(out,sub,b,depth+1);
}
inline States read_set(fp::wire::Reader& in,fp::Budget& b){
    States out;const auto n=in.count();
    for(std::size_t i=0;i<n;++i){b.tick();auto x=in.number(';');fp::require(out.empty()||x>*out.rbegin(),"noncanonical state order");out.insert(x);}
    return out;
}
inline std::string identity(const Kripke& g,const CTL& q,fp::Budget& b){
    auto out=graph_identity(g,b);formula(out,q,b,1);return out;
}
}
// Serialization carries exact graph and formula (including initial states),
// checked rows. A corresponding FSP1 proof uses the existing Firestone codec. Loading never trusts
// a status field: validate against the consumer's original graph/formula.
inline std::string serialize_ctl(const Kripke& g,const CTL& q,const CTLEvidence& evidence,fp::Limits limits={}){
    fp::Budget b(limits);(void)ctl_detail::replay(g,q,evidence,b);
    std::string out="HPCTL1;";
    temporal_wire::string(out,temporal_wire::identity(g,q,b),b);
    temporal_wire::number(out,evidence.rows.size(),b);
    for(const auto& row:evidence.rows){
        temporal_wire::indices(out,row.satisfying,b);
        temporal_wire::number(out,row.iterations.size(),b);
        for(const auto& set:row.iterations)temporal_wire::indices(out,set,b);
    }
    return out;
}
inline CTLEvidence deserialize_ctl(const Kripke& g,const CTL& q,std::string_view bytes,fp::Limits limits={}){
    fp::Budget b(limits);
    fp::require(bytes.substr(0,7)=="HPCTL1;","CTL wire magic mismatch");
    fp::bounded(bytes.size()<=limits.bytes,"CTL wire byte limit");
    fp::wire::Reader in(bytes.substr(7),b);
    fp::require(in.take()==temporal_wire::identity(g,q,b),"CTL graph or formula identity mismatch");
    CTLEvidence out;const auto n=in.count();
    for(std::size_t i=0;i<n;++i){
        CTLRow row;row.satisfying=temporal_wire::read_set(in,b);
        auto count=in.count();for(std::size_t j=0;j<count;++j)row.iterations.push_back(temporal_wire::read_set(in,b));
        out.rows.push_back(std::move(row));
    }
    in.end();out.status=fp::Status::Checked;(void)ctl_detail::replay(g,q,out,b);
    out.detail="decoded and replayed finite CTL proof";return out;
}
inline std::string serialize_safety(const Kripke& g,const States& safe,const Evidence& evidence,fp::Limits limits={}){
    fp::Budget b(limits);auto verified=safety_detail::replay(g,safe,evidence,b);
    std::string out="HPSAFE1;";
    temporal_wire::string(out,temporal_wire::graph_identity(g,b),b);
    temporal_wire::indices(out,safe,b);
    temporal_wire::number(out,verified.status==fp::Status::Checked?0:1,b);
    temporal_wire::indices(out,evidence.invariant,b);temporal_wire::indices(out,evidence.trace,b);
    return out;
}
inline Evidence deserialize_safety(const Kripke& g,const States& safe,std::string_view bytes,fp::Limits limits={}){
    fp::Budget b(limits);fp::require(bytes.substr(0,8)=="HPSAFE1;","safety wire magic mismatch");
    fp::bounded(bytes.size()<=limits.bytes,"safety wire byte limit");
    fp::wire::Reader in(bytes.substr(8),b);
    fp::require(in.take()==temporal_wire::graph_identity(g,b)&&temporal_wire::read_set(in,b)==safe,"safety model identity mismatch");
    auto tag=in.number(';');fp::require(tag<=1,"invalid safety verdict");
    Evidence out;out.status=tag==0?fp::Status::Checked:fp::Status::Counterexample;
    out.invariant=temporal_wire::read_set(in,b);auto n=in.count();
    for(std::size_t i=0;i<n;++i)out.trace.push_back(in.number(';'));
    in.end();(void)safety_detail::replay(g,safe,out,b);return out;
}
}
