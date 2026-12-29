#pragma once
#include "CTLHOL.hpp"
#include <libproof/Serialization.hpp>
namespace henpeck::algorithms::model_checking {
namespace temporal_wire {
inline void number(std::string& out,std::size_t n,fp::Budget& b){
    b.tick();fp::wire::num(out,n);fp::wire::check_size(out,b.limits());
}
inline void string(std::string& out,const std::string& v,fp::Budget& b){
    const auto length=std::to_string(v.size());
    fp::wire::check_size(out,b.limits());
    const auto remaining=b.limits().bytes-out.size();
    fp::bounded(length.size()<remaining&&v.size()<=remaining-length.size()-1,"temporal wire byte limit");
    b.tick(v.size()+1);
    out+=length;out+=':';out+=v;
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
inline void formula(std::string& out,const CTL& q,fp::Budget& b){
    std::vector<std::pair<const CTL*,std::size_t>> pending{{&q,1}};
    std::size_t count=0;
    while(!pending.empty()){
        auto [node,depth]=pending.back();pending.pop_back();
        b.depth(depth);
        fp::bounded(count<b.limits().nodes,"temporal wire formula limit");
        ++count;
        fp::require(node->args().size()==ctl_detail::arity(node->kind()),"invalid CTL arity");
        number(out,static_cast<std::size_t>(node->kind()),b);string(out,node->name(),b);
        for(auto it=node->args().rbegin();it!=node->args().rend();++it)pending.emplace_back(&*it,depth+1);
    }
}
inline void consume_cells(std::size_t n,std::size_t& remaining){
    fp::bounded(n<=remaining,"temporal wire evidence storage limit");
    remaining-=n;
}
inline State read_state(fp::wire::Reader& in,std::size_t states){
    const auto state=in.number(';');
    fp::require(state<states,"invalid temporal wire state");
    return state;
}
inline States read_set(fp::wire::Reader& in,std::size_t states,std::size_t& remaining){
    const auto n=in.count();
    consume_cells(n,remaining);
    fp::require(n<=states,"oversized temporal state set");
    States out;
    for(std::size_t i=0;i<n;++i){
        const auto state=read_state(in,states);
        fp::require(out.empty()||state>*out.rbegin(),"noncanonical state order");
        out.insert(out.end(),state);
    }
    return out;
}
inline std::vector<State> read_path(fp::wire::Reader& in,std::size_t states,std::size_t& remaining){
    const auto n=in.count();
    consume_cells(n,remaining);
    std::vector<State> path;
    for(std::size_t i=0;i<n;++i)path.push_back(read_state(in,states));
    return path;
}
inline void require_identity(fp::wire::Reader& in,const std::string& expected,fp::Budget& b,const char* message){
    const auto supplied=in.take();
    fp::require(supplied.size()==expected.size(),message);
    b.tick(supplied.size());
    fp::require(supplied==expected,message);
}
inline std::string identity(const Kripke& g,const CTL& q,fp::Budget& b){
    auto out=graph_identity(g,b);formula(out,q,b);return out;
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
    temporal_wire::require_identity(in,temporal_wire::identity(g,q,b),b,"CTL graph or formula identity mismatch");
    CTLEvidence out;const auto n=in.count();
    auto remaining=limits.nodes;
    temporal_wire::consume_cells(n,remaining);
    const auto states=g.successors.size();
    for(std::size_t i=0;i<n;++i){
        CTLRow row;row.satisfying=temporal_wire::read_set(in,states,remaining);
        const auto count=in.count();
        temporal_wire::consume_cells(count,remaining);
        fp::require(count==0||count-1<=states,"too many fixpoint iterations");
        for(std::size_t j=0;j<count;++j)row.iterations.push_back(temporal_wire::read_set(in,states,remaining));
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
    temporal_wire::require_identity(in,temporal_wire::graph_identity(g,b),b,"safety model identity mismatch");
    auto safe_cells=limits.nodes;
    const auto states=g.successors.size();
    fp::require(temporal_wire::read_set(in,states,safe_cells)==safe,"safety property identity mismatch");
    auto tag=in.number(';');fp::require(tag<=1,"invalid safety verdict");
    Evidence out;out.status=tag==0?fp::Status::Checked:fp::Status::Counterexample;
    auto remaining=limits.nodes;
    out.invariant=temporal_wire::read_set(in,states,remaining);
    out.trace=temporal_wire::read_path(in,states,remaining);
    in.end();(void)safety_detail::replay(g,safe,out,b);return out;
}
}
