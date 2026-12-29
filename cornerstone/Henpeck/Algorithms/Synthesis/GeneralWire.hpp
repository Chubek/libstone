#pragma once
#include "General.hpp"

namespace henpeck::algorithms::synthesis::general {
// Canonical, length-delimited generator specification. A load reconstructs
// and validates the bounded frontier from the source rules; no serialized
// cached terms are treated as trusted grammar membership.
inline std::string serialize_plan(const Plan& plan,p::Limits limits={}){
    std::string out="HGP1;";
    p::field(out,p::serialize_theory(plan.theory(),limits));
    p::wire::num(out,plan.height());
    const auto& targets=plan.domain().targets;
    p::wire::num(out,targets.size());
    for(const auto& t:targets){
        p::field(out,t.name);p::field(out,t.start);
        p::wire::num(out,t.formals.size());
        for(const auto& f:t.formals)p::wire::emit_term(out,f);
        p::wire::num(out,t.categories.size());
        for(const auto& c:t.categories){
            p::field(out,c.name);p::field(out,c.type.key());
            p::wire::num(out,c.rules.size());
            for(const auto& r:c.rules){
                p::wire::emit_term(out,r.semantics);p::wire::num(out,r.holes.size());
                for(const auto& h:r.holes){
                    p::wire::emit_term(out,h.variable);p::field(out,h.nonterminal);p::wire::check_size(out,limits);
                }
                p::wire::check_size(out,limits);
            }
            p::wire::check_size(out,limits);
        }
    }
    p::wire::check_size(out,limits);return out;
}
inline Plan deserialize_plan(std::string_view input,p::Limits limits={}){
    p::bounded(input.size()<=limits.bytes,"plan byte limit");
    p::require(input.substr(0,5)=="HGP1;","invalid plan magic");
    p::Budget b(limits);p::wire::Reader r(input.substr(5),b);
    auto theory=p::deserialize_theory(r.take(),limits);auto height=r.number(';');
    Domain domain;auto targets=r.count();p::bounded(targets<=64,"target limit");
    for(std::size_t i=0;i<targets;++i){
        Target t{r.str(),r.str(),{},{}};
        auto formals=r.count();p::bounded(formals<=64,"formal limit");
        for(std::size_t j=0;j<formals;++j)t.formals.push_back(p::wire::term(r.take(),b));
        auto categories=r.count();
        for(std::size_t j=0;j<categories;++j){
            auto name=r.str();auto type=p::wire::type(r.take(),b);
            Category c{std::move(name),std::move(type),{}};
            auto rules=r.count();
            for(std::size_t k=0;k<rules;++k){
                Rule rule{p::wire::term(r.take(),b),{}};
                auto holes=r.count();p::bounded(holes<=64,"hole limit");
                for(std::size_t h=0;h<holes;++h)rule.holes.push_back({p::wire::term(r.take(),b),r.str()});
                c.rules.push_back(std::move(rule));
            }
            t.categories.push_back(std::move(c));
        }
        domain.targets.push_back(std::move(t));
    }
    r.end();auto local=limits;local.steps-=b.used();
    Plan plan(std::move(theory),std::move(domain),height,local);
    p::require(serialize_plan(plan,limits)==input,"noncanonical plan");
    return plan;
}
// Emits an embeddable C++17 factory. The generated plan is built once on
// demand, independently of any dynamic problem. No compiler invocation or
// native callbacks are embedded in the generated source.
inline std::string emit_cpp(const Plan& plan,std::string name,p::Limits limits={}){
    p::require(!name.empty()&&name.size()<=128,"invalid generated namespace");
    for(std::size_t i=0;i<name.size();++i){
        const auto c=name[i];
        p::require((c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||(i>0&&c>='0'&&c<='9'),"invalid generated namespace");
    }
    name="hp_synth_"+name;
    auto wire=serialize_plan(plan,limits);
    std::string out="#pragma once\n#include <Algorithms/Synthesis/GeneralWire.hpp>\nnamespace "+name+" {\n";
    out+="inline const henpeck::algorithms::synthesis::general::Plan& plan(){\n"
         "    static const char data[] =\n";
    const char* hex="0123456789abcdef";
    p::bounded(wire.size()<=limits.bytes/5,"generated source size limit");
    for(std::size_t i=0;i<wire.size();++i){
        if(i%32==0)out+="    \"";
        auto c=static_cast<unsigned char>(wire[i]);out+="\\x";out+=hex[c>>4];out+=hex[c&15];
        if(i%32==31||i+1==wire.size())out+="\"\n";
    }
    out+="    ;\n    static const auto value=henpeck::algorithms::synthesis::general::deserialize_plan("
         "std::string_view(data,sizeof(data)-1));\n    return value;\n}\n}\n";
    p::wire::check_size(out,limits);return out;
}
inline void emit_candidate(std::string& out,const Candidate& c,p::Limits limits){
    p::bounded(c.size()<=64,"candidate target limit");p::wire::num(out,c.size());
    for(const auto& x:c){p::wire::emit_term(out,x);p::wire::check_size(out,limits);}
}
inline Candidate read_candidate(p::wire::Reader& r,p::Budget& b){
    Candidate c;auto n=r.count();p::bounded(n<=64,"candidate target limit");
    for(std::size_t i=0;i<n;++i)c.push_back(p::wire::term(r.take(),b));
    return c;
}
inline std::string serialize_evidence(const Evidence& e,p::Limits limits={}){
    p::require(bool(e.candidate)==bool(e.proof),"incomplete joint evidence");
    std::string out="HGE1;";
    p::wire::num(out,e.optimal?1:0);p::wire::num(out,e.infeasible?1:0);p::wire::num(out,e.candidate?1:0);
    if(e.candidate){emit_candidate(out,*e.candidate,limits);p::field(out,p::serialize(*e.proof,limits));}
    p::bounded(e.refutations.size()<=limits.nodes,"refutation count limit");p::wire::num(out,e.refutations.size());
    for(const auto& entry:e.refutations){
        emit_candidate(out,entry.first,limits);p::bounded(entry.second.size()<=64,"valuation count limit");
        p::wire::num(out,entry.second.size());
        for(const auto& [v,n]:entry.second){
            p::wire::emit_term(out,v);p::bounded(n.bit_length()<=limits.bits,"valuation bit limit");p::field(out,n.to_string());
            p::wire::check_size(out,limits);
        }
    }
    p::wire::check_size(out,limits);return out;
}
inline Evidence deserialize_evidence(std::string_view input,p::Limits limits={}){
    p::bounded(input.size()<=limits.bytes,"evidence byte limit");p::require(input.substr(0,5)=="HGE1;","invalid joint evidence magic");
    p::Budget b(limits);p::wire::Reader r(input.substr(5),b);Evidence e;
    auto op=r.number(';'),no=r.number(';'),has=r.number(';');
    p::require(op<=1&&no<=1&&has<=1,"invalid joint evidence flags");
    e.optimal=op!=0;e.infeasible=no!=0;
    if(has){e.candidate=read_candidate(r,b);e.proof=p::deserialize(r.take(),limits);}
    auto count=r.count();
    for(std::size_t i=0;i<count;++i){
        auto c=read_candidate(r,b);auto n=r.count();p::bounded(n<=64,"valuation count limit");p::Values values;
        for(std::size_t j=0;j<n;++j){
            auto v=p::wire::term(r.take(),b);auto value=p::wire::integer(r.take(),b);
            p::require(values.emplace(std::move(v),std::move(value)).second,"duplicate valuation variable");
        }
        p::require(e.refutations.emplace(std::move(c),std::move(values)).second,"duplicate tuple refutation");
    }
    r.end();p::require(serialize_evidence(e,limits)==input,"noncanonical joint evidence");return e;
}
template<class CostModel=Cost>
inline p::Diagnostic replay_serialized(const Plan& plan,const Problem& problem,const CostModel& cost,std::string_view bytes,
                                        const p::Policy& policy={},p::Limits limits={}){
    try{return replay(plan,problem,cost,deserialize_evidence(bytes,limits),policy,limits);}
    catch(const p::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
// Backends can submit a HOL model of the translated artifact and a proof of
// semantic equality. This checks the model, not the native code/decoder.
inline bool verify_translation(const Plan& plan,const Problem& q,const Candidate& source,
                               const p::Certificate& source_proof,const Candidate& translated,
                               const std::vector<p::Certificate>& equalities,const p::Policy& policy={},p::Limits limits={}){
    if(source.size()!=translated.size()||source.size()!=equalities.size()||
       !verify(plan,q,source,source_proof,policy,limits))return false;
    try{
        p::Budget b(limits);
        for(std::size_t i=0;i<source.size();++i){
            const auto& f=plan.domain().targets[i].formals;
            plan.theory().validate(translated[i],b);
            free_in(translated[i],std::set<p::Term>(f.begin(),f.end()),b);
            p::Judgment goal{{},p::equal(source[i],translated[i])};
            if(goal!=equalities[i].claim)return false;
            auto local=limits;local.steps-=b.used();
            auto checked=p::Kernel().check(plan.theory(),equalities[i],policy,local);
            if(!checked)return false;
            b.tick(checked.steps);
        }
        return true;
    }catch(const p::Error&){return false;}
}
}
