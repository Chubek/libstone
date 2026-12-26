#pragma once
#include "Kernel.hpp"
#include <string_view>

namespace Firestone::proof {
namespace wire {
class Reader {
    std::string_view input_;
    std::size_t position_=0;
    Budget& budget_;
public:
    Reader(std::string_view in,Budget& b):input_(in),budget_(b){bounded(in.size()<=b.limits().bytes,"wire byte limit");}
    bool done()const noexcept{return position_==input_.size();}
    std::size_t number(char delimiter){
        budget_.tick();require(position_<input_.size(),"truncated number");
        const auto start=position_;std::size_t n=0;
        while(position_<input_.size()&&input_[position_]!=delimiter){
            auto c=input_[position_++];require(c>='0'&&c<='9',"invalid decimal");
            require(position_==start+1||input_[start]!='0',"noncanonical decimal");
            require(n<=(std::numeric_limits<std::size_t>::max()-static_cast<unsigned>(c-'0'))/10,"decimal overflow");
            n=n*10+static_cast<unsigned>(c-'0');
        }
        require(position_>start&&position_<input_.size(),"truncated decimal");
        ++position_;return n;
    }
    std::string_view take(){
        auto size=number(':');require(size<=input_.size()-position_,"truncated wire field");
        auto text=input_.substr(position_,size);position_+=size;return text;
    }
    std::size_t count(){auto n=number(';');bounded(n<=budget_.limits().nodes,"wire table limit");return n;}
    std::string str(){return std::string(take());}
    void end()const{require(done(),"trailing wire data");}
};
inline Type type(std::string_view input,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);bounded(input.size()<=structural_limit,"type key limit");
    Reader r(input,b);auto k=r.number(';');require(k<=static_cast<unsigned>(Sort::Arrow),"invalid sort tag");auto name=r.str();auto width=r.str();
    auto result=Type::boolean();
    switch(static_cast<Sort>(k)){
    case Sort::Bool:break;
    case Sort::Int:result=Type::integer();break;
    case Sort::Nat:result=Type::natural();break;
    case Sort::BitVector:{auto data=width+";";Reader w(data,b);auto n=w.number(';');w.end();result=Type::bits(n);break;}
    case Sort::Named:result=Type::named(name);break;
    case Sort::Arrow:{
        auto a=type(r.take(),b,depth+1),c=type(r.take(),b,depth+1);
        result=Type::arrow(a,c);break;
    }
    default:throw Error("unknown type tag");
    }
    r.end();require(result.key()==input,"noncanonical type");return result;
}
inline Term term(std::string_view input,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);bounded(input.size()<=structural_limit,"term key limit");
    Reader r(input,b);auto tag=r.number(';');bounded(tag<=static_cast<unsigned>(Op::BvUle),"unknown term tag");
    auto k=static_cast<Op>(tag);auto t=type(r.take(),b,depth+1);auto name=r.str(),index=r.str();
    auto binder=r.take();std::vector<Term> args;
    while(!r.done()){bounded(args.size()<2,"term arity limit");args.push_back(term(r.take(),b,depth+1));}
    auto result=Term::truth(false);
    switch(k){
    case Op::Free:result=Term::free(name,t);break;
    case Op::Bound:{auto data=index+";";Reader i(data,b);result=Term::bound(i.number(';'),t);i.end();break;}
    case Op::Constant:result=Term::constant(name,t);break;
    case Op::True:result=Term::truth(true);break;
    case Op::False:break;
    case Op::Number:
        bounded(name.size()<=1300,"number text limit");result=Term::number(Integer(name),t);break;
    case Op::Lambda:case Op::Forall:case Op::Exists:
        require(args.size()==1,"binder term arity");result=Term::bind(k,type(binder,b,depth+1),args[0]);break;
    default:result=Term::apply(k,std::move(args));break;
    }
    require(result.key()==input,"noncanonical term");return result;
}
inline void num(std::string& out,std::size_t n){out+=std::to_string(n)+";";}
inline void emit_term(std::string& out,const Term& t){
    require(!t.contains_local(),"cannot serialize an unbound elaborator local");
    field(out,t.key());
}
inline void emit_judgment(std::string& out,const Judgment& j){
    num(out,j.assumptions.size());for(const auto& a:j.assumptions)emit_term(out,a);emit_term(out,j.conclusion);
}
inline Judgment judgment(Reader& r,Budget& b){
    auto n=r.count();Context gamma;std::optional<Term> prior;
    for(std::size_t i=0;i<n;++i){
        auto t=term(r.take(),b);require(!prior||*prior<t,"noncanonical context order");prior=t;gamma.insert(std::move(t));
    }
    return {std::move(gamma),term(r.take(),b)};
}
inline Integer integer(std::string_view in,Budget& b){
    bounded(in.size()<=1300,"integer text limit");
    Integer v(in);require(v.to_string()==in,"noncanonical signed integer");return checked_integer(v,b);
}
inline void check_size(const std::string& out,const Limits& limits){bounded(out.size()<=limits.bytes,"encoded byte limit");}
}
inline std::string serialize(const Certificate& cert,Limits limits={}){
    std::string out="FSP1;";
    wire::check_size(out,limits);
    bounded(cert.theory_identity.size()<=limits.bytes,"certificate theory identity limit");
    wire::num(out,cert.version);field(out,cert.theory_identity);wire::check_size(out,limits);
    bounded(cert.nodes.size()<=limits.nodes,"certificate node limit");
    wire::num(out,cert.nodes.size());wire::num(out,cert.root);
    for(const auto& n:cert.nodes){
        bounded(n.premises.size()<=limits.nodes&&n.terms.size()<=limits.nodes&&n.clauses.size()<=limits.nodes&&n.weights.size()<=limits.nodes,"certificate payload limit");
        bounded(n.name.size()<=limits.bytes,"certificate name limit");
        wire::num(out,static_cast<unsigned>(n.rule));wire::num(out,n.premises.size());
        for(auto p:n.premises){wire::num(out,p);wire::check_size(out,limits);}
        wire::num(out,n.terms.size());for(const auto& t:n.terms){wire::emit_term(out,t);wire::check_size(out,limits);}
        field(out,n.name);wire::check_size(out,limits);wire::num(out,n.clauses.size());
        for(const auto& c:n.clauses){bounded(c.size()<=limits.nodes,"clause size limit");wire::num(out,c.size());wire::check_size(out,limits);for(auto l:c){field(out,std::to_string(l));wire::check_size(out,limits);}}
        wire::num(out,n.weights.size());
        for(const auto& w:n.weights){bounded(w.bit_length()<=limits.bits&&w.bit_length()<=4096,"integer encoding limit");field(out,w.to_string());wire::check_size(out,limits);}
        wire::check_size(out,limits);
    }
    bounded(cert.claim.assumptions.size()<=limits.nodes,"claim assumption limit");
    wire::num(out,cert.claim.assumptions.size());
    for(const auto& a:cert.claim.assumptions){wire::emit_term(out,a);wire::check_size(out,limits);}
    wire::emit_term(out,cert.claim.conclusion);wire::check_size(out,limits);return out;
}
inline Certificate deserialize(std::string_view input,Limits limits={}){
    Budget b(limits);bounded(input.size()<=limits.bytes,"certificate byte limit");
    require(input.substr(0,5)=="FSP1;","certificate magic mismatch");
    wire::Reader r(input.substr(5),b);auto version=r.number(';');require(version==certificate_version,"certificate version mismatch");
    auto identity=r.str();auto size=r.count();auto root=r.number(';');std::vector<ProofNode> nodes;
    require(size!=0&&root<size,"bad certificate root");
    require(size<=input.size(),"truncated proof table");
    nodes.reserve(size);
    for(std::size_t i=0;i<size;++i){
        auto tag=r.number(';');require(tag<=static_cast<unsigned>(Rule::BitBlastRUP),"invalid rule tag");
        ProofNode n(static_cast<Rule>(tag));auto p=r.count();
        for(std::size_t j=0;j<p;++j){auto ref=r.number(';');require(ref<i,"forward proof reference");n.premises.push_back(ref);}
        auto t=r.count();for(std::size_t j=0;j<t;++j)n.terms.push_back(wire::term(r.take(),b));
        n.name=r.str();auto c=r.count();
        for(std::size_t j=0;j<c;++j){
            Clause clause;auto k=r.count();
            for(std::size_t z=0;z<k;++z){
                auto l=wire::integer(r.take(),b);require(l>=Integer(-std::numeric_limits<Literal>::max())&&l<=Integer(std::numeric_limits<Literal>::max())&&!l.is_zero(),"invalid literal");
                clause.push_back(static_cast<Literal>(l.to_int64()));
            }
            n.clauses.push_back(std::move(clause));
        }
        auto w=r.count();for(std::size_t j=0;j<w;++j)n.weights.push_back(wire::integer(r.take(),b));
        nodes.push_back(std::move(n));
    }
    auto claim=wire::judgment(r,b);r.end();
    return {certificate_version,std::move(identity),std::move(nodes),root,std::move(claim)};
}
// The snapshot identity is itself a canonical serialization, including every
// declared symbol and definition. Load declarations only through Theory's API.
inline std::string serialize_theory(const Theory& theory,Limits limits={}){return theory.identity(limits);}
inline Theory deserialize_theory(std::string_view input,Limits limits={}){
    bounded(input.size()<=limits.bytes,"theory byte limit");
    Budget b(limits);constexpr std::string_view classical="Firestone.HOL.classical.1;",intuitionistic="Firestone.HOL.intuitionistic.1;";
    auto logic=Logic::ClassicalHOL;
    auto header=classical;
    if(input.substr(0,intuitionistic.size())==intuitionistic){logic=Logic::IntuitionisticHOL;header=intuitionistic;}
    require(input.substr(0,header.size())==header,"theory magic mismatch");
    wire::Reader r(input.substr(header.size()),b);
    const auto count=[&](){auto data=r.str()+";";wire::Reader n(data,b);auto value=n.count();n.end();return value;};
    Theory theory(logic);auto sorts=count();
    for(std::size_t i=0;i<sorts;++i)theory=theory.with_sort(r.str());
    std::map<std::string,Type> signature;
    auto constants=count();
    for(std::size_t i=0;i<constants;++i){auto name=r.str();auto t=wire::type(r.take(),b);require(signature.emplace(name,t).second,"duplicate serialized constant");}
    std::map<std::string,Term> definitions;
    auto defs=count();
    for(std::size_t i=0;i<defs;++i){auto name=r.str();auto value=wire::term(r.take(),b);require(definitions.emplace(name,value).second,"duplicate serialized definition");}
    for(const auto& p:signature)if(!definitions.count(p.first))theory=theory.with_constant(p.first,p.second,limits);
    while(!definitions.empty()){
        bool changed=false;
        for(auto i=definitions.begin();i!=definitions.end();){
            b.tick();auto s=signature.find(i->first);require(s!=signature.end()&&s->second==i->second.type(),"definition signature mismatch");
            bool ready=true;
            const auto visit=[&](auto&& self,const Term& t)->void{
                b.tick();if(t.op()==Op::Constant&&!theory.constants().count(t.symbol())){
                    require(definitions.count(t.symbol())!=0,"unknown definition dependency");ready=false;
                }
                for(const auto& a:t.args())self(self,a);
            };
            visit(visit,i->second);
            if(!ready){++i;continue;}
            theory=theory.with_definition(i->first,i->second,limits);i=definitions.erase(i);changed=true;
        }
        require(changed,"cyclic theory definitions");
    }
    auto axioms=count();
    for(std::size_t i=0;i<axioms;++i){auto name=r.str();auto value=wire::term(r.take(),b);theory=theory.with_axiom(name,value,limits);}
    r.end();require(theory.identity(limits)==input,"noncanonical theory");return theory;
}
inline CheckResult check_serialized(const Theory& theory,std::string_view input,const Policy& policy={},Limits limits={}){
    try{return Kernel().check(theory,deserialize(input,limits),policy,limits);}
    catch(const Error& e){return {{},{e.status(),e.what(),{}},0};}
    catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}},0};}
    catch(const std::exception& e){return {{},{Status::Error,e.what(),{}},0};}
}
}
