#pragma once
#include <libproof/Term.hpp>
#include <functional>
#include <string_view>
#include <unordered_map>

namespace Henpeck::proofgen {
using Integer=Firestone::proof::Integer;
using Limits=Firestone::proof::Limits;
using Budget=Firestone::proof::Budget;
using Error=Firestone::proof::Error;
using Status=Firestone::proof::Status;
using Firestone::proof::require;
using Firestone::proof::bounded;

enum class Ty { Unit, Bool, Nat, Int, BV64, Pair, Function, Data };
struct Type {
    Ty kind{Ty::Unit};
    std::string name{};
    std::vector<Type> args{};
};
inline bool operator==(const Type& a,const Type& b){return a.kind==b.kind&&a.name==b.name&&a.args==b.args;}
inline bool operator!=(const Type& a,const Type& b){return !(a==b);}
inline Type unit_type(){return {Ty::Unit};}
inline Type bool_type(){return {Ty::Bool};}
inline Type nat_type(){return {Ty::Nat};}
inline Type int_type(){return {Ty::Int};}
inline Type bv64_type(){return {Ty::BV64};}
inline Type pair_type(Type a,Type b){return {Ty::Pair,"",{std::move(a),std::move(b)}};}
inline Type function_type(std::vector<Type> inputs,Type result){inputs.push_back(std::move(result));return {Ty::Function,"",std::move(inputs)};}
inline Type data_type(std::string name){return {Ty::Data,std::move(name),{}};}
inline bool numeric(const Type& t){return t.kind==Ty::Nat||t.kind==Ty::Int||t.kind==Ty::BV64;}
inline std::string type_name(Ty t){
    switch(t){case Ty::Unit:return "Unit";case Ty::Bool:return "Bool";case Ty::Nat:return "Nat";case Ty::Int:return "Int";case Ty::BV64:return "BV64";case Ty::Pair:return "Pair";case Ty::Function:return "Function";case Ty::Data:return "Data";}
    throw Error("invalid IR type");
}
enum class Op {
    Unit,Bool,Number,Var,Let,Lambda,Apply,Call,Pair,First,Second,If,Prim,
    NatRec,Construct,Match,Branch,Fold,GroupFold
};
struct Expr {
    Op op{Op::Unit};
    Type type{};
    std::string text{};
    std::vector<Expr> kids{};
    std::vector<std::string> names{};
};
inline bool operator==(const Expr& a,const Expr& b){return a.op==b.op&&a.type==b.type&&a.text==b.text&&a.names==b.names&&a.kids==b.kids;}
inline bool operator!=(const Expr& a,const Expr& b){return !(a==b);}
struct Param { std::string name; Type type; };
struct Function { std::string name; std::vector<Param> params; Type result; Expr body; };
struct Constructor { std::string name; std::vector<Type> fields; };
struct Datatype { std::string name; std::vector<Constructor> constructors; };
struct Program { std::vector<Datatype> data; std::vector<Function> functions; std::string entry; };
inline bool operator==(const Param& a,const Param& b){return a.name==b.name&&a.type==b.type;}
inline bool operator==(const Function& a,const Function& b){return a.name==b.name&&a.params==b.params&&a.result==b.result&&a.body==b.body;}
inline bool operator==(const Constructor& a,const Constructor& b){return a.name==b.name&&a.fields==b.fields;}
inline bool operator==(const Datatype& a,const Datatype& b){return a.name==b.name&&a.constructors==b.constructors;}
inline bool operator==(const Program& a,const Program& b){return a.data==b.data&&a.functions==b.functions&&a.entry==b.entry;}
inline bool operator!=(const Program& a,const Program& b){return !(a==b);}
inline Expr number(Integer n,Type t=nat_type()){return {Op::Number,std::move(t),n.to_string()};}
inline Expr boolean(bool b){return {Op::Bool,bool_type(),b?"true":"false"};}
inline Expr variable(std::string n,Type t){return {Op::Var,std::move(t),std::move(n)};}
inline Expr primitive(std::string n,Type t,std::vector<Expr> args){return {Op::Prim,std::move(t),std::move(n),std::move(args)};}
inline const Function& function(const Program& p,std::string_view name){
    for(auto& f:p.functions)if(f.name==name)return f;
    throw Error("unknown ProofGen function: "+std::string(name));
}
inline const Datatype& datatype(const Program& p,std::string_view name){
    for(auto& d:p.data)if(d.name==name)return d;
    throw Error("unknown ProofGen datatype: "+std::string(name));
}
inline const Constructor& constructor(const Datatype& d,std::string_view name){
    for(auto& c:d.constructors)if(c.name==name)return c;
    throw Error("unknown ProofGen constructor: "+std::string(name));
}
inline const Function& entry(const Program& p){return function(p,p.entry);}
inline void valid_name(const std::string& n){
    Firestone::proof::check_name(n);
    require(!n.empty(),"empty ProofGen name");
}
inline Integer literal(std::string_view s,const Type& t,const Limits& limits={}){
    require(!s.empty(),"empty numeric literal");
    bounded(s.size()<=limits.bytes&&s.size()-std::min(s.size(),std::size_t(2))<=limits.bits,
            "numeric literal exceeds limit");
    if(s.front()=='-'&&t.kind!=Ty::Int)throw Error("negative unsigned literal");
    require(s.front()!='+',"noncanonical numeric literal");
    Integer n(s);
    require(n.to_string()==s,"noncanonical numeric literal");
    bounded(n.bit_length()<=limits.bits,"numeric literal bit limit");
    if(t.kind==Ty::BV64)require(n.bit_length()<=64,"BV64 literal out of range");
    return n;
}
// A GroupFold has a scrutinee followed by family groups (Branch nodes whose
// text is the datatype, type is its result, and children are constructor
// branches). All methods capture the surrounding environment. Paths are
// derived from the declared positive field types, not supplied by an artifact.
using FoldResults=std::map<std::string,Type,std::less<>>;
struct FoldHypothesis {Type type;std::vector<unsigned> path;};
inline bool contains_data(const Type& t){
    if(t.kind==Ty::Data)return true;
    for(const auto& a:t.args)if(contains_data(a))return true;
    return false;
}
inline std::vector<FoldHypothesis> fold_hypotheses(const Type& field,const FoldResults& results,Budget& b,std::size_t depth=0){
    b.tick();b.depth(depth);
    if(field.kind==Ty::Data){auto it=results.find(field.name);if(it!=results.end())return {{it->second,{}}};return {};}
    std::vector<FoldHypothesis> out;
    if(field.kind==Ty::Pair){
        require(field.args.size()==2,"malformed positive pair field");
        for(unsigned i=0;i<2;++i){auto hs=fold_hypotheses(field.args[i],results,b,depth+1);
            for(auto& h:hs){h.path.insert(h.path.begin(),i);out.push_back(std::move(h));}}
    }else if(field.kind==Ty::Function){
        require(!field.args.empty(),"malformed positive function field");
        auto hs=fold_hypotheses(field.args.back(),results,b,depth+1);
        std::vector<Type> domains(field.args.begin(),field.args.end()-1);
        for(auto& h:hs){h.path.insert(h.path.begin(),2);h.type=function_type(domains,h.type);out.push_back(std::move(h));}
    }
    return out;
}
inline FoldResults fold_results(const Expr& e){
    FoldResults results;
    for(std::size_t i=1;i<e.kids.size();++i)require(results.emplace(e.kids[i].text,e.kids[i].type).second,"duplicate group fold family");
    return results;
}
inline bool has_group_fold(const Expr& e){
    if(e.op==Op::GroupFold)return true;
    for(const auto& x:e.kids)if(has_group_fold(x))return true;
    return false;
}
inline bool has_group_fold(const Program& p){for(const auto& f:p.functions)if(has_group_fold(f.body))return true;return false;}
namespace ir_detail {
using Env=std::map<std::string,Type,std::less<>>;
inline bool equality_type(const Type& t){return t.kind==Ty::Unit||t.kind==Ty::Bool||numeric(t);}
class Checker {
    const Program& p_;
    Budget budget_;
    std::size_t nodes_{}, bytes_{};
    std::map<std::string,std::set<std::string>,std::less<>> calls_;
    std::string owner_;
    void node(std::size_t d){
        budget_.tick();budget_.depth(d);bounded(d<=512,"hard structural depth limit");
        bounded(++nodes_<=budget_.limits().nodes,"ProofGen IR node limit");
    }
    void string_limit(const std::string& s){
        bounded(s.size()<=budget_.limits().bytes-bytes_,"ProofGen IR byte limit");bytes_+=s.size();
    }
    void type(const Type& t,std::size_t depth=0){
        node(depth);string_limit(t.name);
        switch(t.kind){
            case Ty::Unit:case Ty::Bool:case Ty::Nat:case Ty::Int:case Ty::BV64:
                require(t.args.empty()&&t.name.empty(),"malformed scalar type");return;
            case Ty::Pair:require(t.name.empty()&&t.args.size()==2,"malformed pair type");break;
            case Ty::Function:require(t.name.empty()&&!t.args.empty(),"malformed function type");break;
            case Ty::Data:require(t.args.empty(),"malformed data type");valid_name(t.name);(void)datatype(p_,t.name);return;
            default:throw Error("bad type tag");
        }
        for(const auto& a:t.args)type(a,depth+1);
    }
    void positive_field(const Type& t){
        budget_.tick();
        if(t.kind==Ty::Function){
            for(std::size_t i=0;i+1<t.args.size();++i)require(!contains_data(t.args[i]),"negative datatype occurrence in field");
            positive_field(t.args.back());
        }else if(t.kind==Ty::Pair)for(const auto& a:t.args)positive_field(a);
    }
    void shape(const Expr& e,std::size_t k,std::size_t n=0,bool text=false){
        require(e.kids.size()==k&&e.names.size()==n&&(text||e.text.empty()),"malformed IR expression");
    }
    void binder(Env& env,const std::string& name,const Type& t,std::set<std::string>& seen){
        valid_name(name);require(seen.insert(name).second,"duplicate binder");env[name]=t;
    }
    void primitive_check(const Expr& e){
        require(e.names.empty(),"primitive binders are forbidden");
        const auto n=e.kids.size();
        auto same=[&](std::size_t k){require(n==k,"primitive arity mismatch");for(auto& x:e.kids)require(x.type==e.kids[0].type,"primitive operand mismatch");};
        if(e.text=="not"){same(1);require(e.type==bool_type()&&e.kids[0].type==bool_type(),"not expects Bool");return;}
        if(e.text=="and"||e.text=="or"||e.text=="imp"){same(2);require(e.type==bool_type()&&e.kids[0].type==bool_type(),"logical primitive expects Bool");return;}
        if(e.text=="eq"){same(2);require(e.type==bool_type()&&equality_type(e.kids[0].type),"equality profile is scalar");return;}
        if(e.text=="lt"||e.text=="le"){same(2);require(e.type==bool_type()&&numeric(e.kids[0].type),"comparison expects numbers");return;}
        if(e.text=="succ"){same(1);require(e.type==nat_type()&&e.kids[0].type==nat_type(),"succ expects Nat");return;}
        if(e.text=="neg"){same(1);require(e.type==e.kids[0].type&&(e.type.kind==Ty::Int||e.type.kind==Ty::BV64),"neg expects Int or BV64");return;}
        if(e.text=="bitnot"){same(1);require(e.type==bv64_type()&&e.kids[0].type==bv64_type(),"bitnot expects BV64");return;}
        if(e.text=="add"||e.text=="sub"||e.text=="mul"){
            same(2);require(numeric(e.type)&&e.type==e.kids[0].type,"numeric primitive type mismatch");return;}
        if(e.text=="bitand"||e.text=="bitor"||e.text=="xor"||e.text=="shl"||e.text=="shr"){
            same(2);require(e.type==bv64_type()&&e.kids[0].type==bv64_type(),"word primitive expects BV64");return;}
        throw Error("unknown ProofGen primitive: "+e.text);
    }
    void expression_node(const Expr& e,std::size_t depth){
        node(depth);type(e.type,depth+1);string_limit(e.text);
        for(auto& n:e.names)string_limit(n);
    }
    void expr(const Expr& e,const Env& env,std::size_t depth){
        expression_node(e,depth);
        auto child=[&](std::size_t i,const Env& v){expr(e.kids[i],v,depth+1);};
        auto each=[&](){for(std::size_t i=0;i<e.kids.size();++i)child(i,env);};
        switch(e.op){
            case Op::Unit:shape(e,0);require(e.type==unit_type(),"unit type mismatch");break;
            case Op::Bool:shape(e,0,0,true);require(e.type==bool_type()&&(e.text=="true"||e.text=="false"),"bad Bool literal");break;
            case Op::Number:shape(e,0,0,true);require(numeric(e.type),"bad number type");(void)literal(e.text,e.type,budget_.limits());break;
            case Op::Var:{
                shape(e,0,0,true);auto it=env.find(e.text);require(it!=env.end()&&it->second==e.type,"unbound or mistyped variable");break;}
            case Op::Let:{
                shape(e,2,0,true);child(0,env);Env nested=env;std::set<std::string> seen;binder(nested,e.text,e.kids[0].type,seen);
                child(1,nested);require(e.type==e.kids[1].type,"let result mismatch");break;}
            case Op::Lambda:{
                require(e.type.kind==Ty::Function,"lambda requires function type");shape(e,1,e.type.args.size()-1);
                Env nested=env;std::set<std::string> seen;for(std::size_t i=0;i<e.names.size();++i)binder(nested,e.names[i],e.type.args[i],seen);
                child(0,nested);require(e.kids[0].type==e.type.args.back(),"lambda result mismatch");break;}
            case Op::Apply:{
                require(!e.kids.empty()&&e.names.empty()&&e.text.empty(),"bad application");each();
                const auto& t=e.kids[0].type;require(t.kind==Ty::Function&&t.args.size()==e.kids.size(),"application arity mismatch");
                for(std::size_t i=1;i<e.kids.size();++i)require(e.kids[i].type==t.args[i-1],"application domain mismatch");
                require(e.type==t.args.back(),"application result mismatch");break;}
            case Op::Call:{
                require(e.names.empty(),"call names forbidden");each();const auto& f=function(p_,e.text);
                require(f.params.size()==e.kids.size()&&f.result==e.type,"call signature mismatch");
                for(std::size_t i=0;i<e.kids.size();++i)require(e.kids[i].type==f.params[i].type,"call argument mismatch");
                calls_[owner_].insert(e.text);break;}
            case Op::Pair:shape(e,2);each();require(e.type==pair_type(e.kids[0].type,e.kids[1].type),"pair type mismatch");break;
            case Op::First:case Op::Second:{
                shape(e,1);each();const auto& t=e.kids[0].type;require(t.kind==Ty::Pair&&e.type==t.args[e.op==Op::First?0:1],"projection mismatch");break;}
            case Op::If:shape(e,3);each();require(e.kids[0].type==bool_type()&&e.kids[1].type==e.type&&e.kids[2].type==e.type,"conditional type mismatch");break;
            case Op::Prim:each();primitive_check(e);break;
            case Op::NatRec:shape(e,3);each();require(e.kids[0].type==nat_type()&&e.kids[1].type==e.type&&
                  e.kids[2].type==function_type({nat_type(),e.type},e.type),"NatRec step mismatch");break;
            case Op::Construct:{
                require(e.type.kind==Ty::Data&&e.names.empty(),"bad constructor");const auto& c=constructor(datatype(p_,e.type.name),e.text);
                require(c.fields.size()==e.kids.size(),"constructor arity mismatch");each();
                for(std::size_t i=0;i<c.fields.size();++i)require(e.kids[i].type==c.fields[i],"constructor field type mismatch");
                break;}
            case Op::Match:case Op::Fold:{
                require(e.text.empty()&&e.names.empty()&&!e.kids.empty(),"bad match");child(0,env);
                const auto& t=e.kids[0].type;require(t.kind==Ty::Data,"match requires data");
                const auto& d=datatype(p_,t.name);require(e.kids.size()==d.constructors.size()+1,"nonexhaustive match");
                for(std::size_t i=0;i<d.constructors.size();++i){
                    const auto& c=d.constructors[i];const auto& branch=e.kids[i+1];expression_node(branch,depth+1);
                    require(branch.op==Op::Branch&&branch.text==c.name&&branch.type==e.type&&branch.kids.size()==1,"bad branch");
                    auto params=c.fields;if(e.op==Op::Fold)for(auto& f:c.fields)if(f==t)params.push_back(e.type);
                    require(params.size()==branch.names.size(),"branch binder count mismatch");
                    Env nested=env;std::set<std::string> seen;for(std::size_t j=0;j<params.size();++j)binder(nested,branch.names[j],params[j],seen);
                    expr(branch.kids[0],nested,depth+2);require(branch.kids[0].type==e.type,"branch result mismatch");
                }break;}
            case Op::GroupFold:{
                require(e.text.empty()&&e.names.empty()&&e.kids.size()>1,"malformed grouped fold");child(0,env);
                auto results=fold_results(e);const auto& t=e.kids[0].type;
                require(t.kind==Ty::Data&&results.count(t.name)&&results.at(t.name)==e.type,"group fold scrutinee/result mismatch");
                for(std::size_t i=1;i<e.kids.size();++i){
                    const auto& g=e.kids[i];expression_node(g,depth+1);require(g.op==Op::Branch&&g.names.empty(),"bad group fold family");
                    const auto& d=datatype(p_,g.text);require(g.kids.size()==d.constructors.size(),"nonexhaustive group fold family");
                    for(std::size_t j=0;j<g.kids.size();++j){
                        const auto& c=d.constructors[j];const auto& branch=g.kids[j];expression_node(branch,depth+2);
                        require(branch.op==Op::Branch&&branch.text==c.name&&branch.type==g.type&&branch.kids.size()==1,"invalid group fold method");
                        auto params=c.fields;
                        for(const auto& f:c.fields)for(const auto& h:fold_hypotheses(f,results,budget_))params.push_back(h.type);
                        require(params.size()==branch.names.size(),"group fold binder count mismatch");
                        Env nested=env;std::set<std::string> seen;
                        for(std::size_t k=0;k<params.size();++k)binder(nested,branch.names[k],params[k],seen);
                        expr(branch.kids[0],nested,depth+3);require(branch.kids[0].type==g.type,"group fold result mismatch");
                    }
                }break;}
            case Op::Branch:throw Error("branch outside match/fold");
            default:throw Error("bad opcode");
        }
    }
public:
    Checker(const Program& p,Limits l):p_(p),budget_(l){}
    void run(){
        string_limit(p_.entry);
        std::set<std::string> data_names,fn_names;bounded(!p_.functions.empty()&&p_.functions.size()<=budget_.limits().nodes,"function count limit");
        for(auto& d:p_.data){node(0);string_limit(d.name);valid_name(d.name);require(data_names.insert(d.name).second,"duplicate datatype");require(!d.constructors.empty(),"empty datatype");
            std::set<std::string> ctor_names;
            for(auto& c:d.constructors){node(0);string_limit(c.name);valid_name(c.name);require(ctor_names.insert(c.name).second,"duplicate constructor");
                for(auto& t:c.fields){type(t);positive_field(t);}}
        }
        // Least fixed point of first-order constructor inhabitation. Function
        // fields are values (closures); their body is checked separately and
        // never invoked just to construct a datatype. No recursive raw value
        // is admitted through the external argument interface.
        std::set<std::string> inhabited;
        std::function<bool(const Type&)> can_build=[&](const Type& t){budget_.tick();if(t.kind==Ty::Data)return inhabited.count(t.name)!=0;
            if(t.kind==Ty::Pair)return can_build(t.args[0])&&can_build(t.args[1]);
            return true;};
        for(bool changed=true;changed;){changed=false;for(const auto& d:p_.data)if(!inhabited.count(d.name)){
            for(const auto& c:d.constructors){bool possible=true;for(const auto& t:c.fields)if(!can_build(t)){possible=false;break;}
                if(possible){inhabited.insert(d.name);changed=true;break;}}}}
        require(inhabited.size()==p_.data.size(),"datatype has no finite inhabitant");
        for(auto& f:p_.functions){node(0);string_limit(f.name);valid_name(f.name);require(fn_names.insert(f.name).second,"duplicate function");type(f.result);}
        (void)entry(p_);
        for(auto& f:p_.functions){
            owner_=f.name;std::set<std::string> seen;Env env;
            for(auto& a:f.params){type(a.type);string_limit(a.name);binder(env,a.name,a.type,seen);}
            expr(f.body,env,0);require(f.body.type==f.result,"function result mismatch");
        }
        std::map<std::string,unsigned,std::less<>> colors;
        std::function<void(const std::string&,std::size_t)> visit=[&](const std::string& f,std::size_t d){
            budget_.tick();budget_.depth(d);bounded(d<=512,"hard call graph depth limit");
            require(colors[f]!=1,"recursive named call; use structural recursion");
            if(colors[f]==2)return;
            colors[f]=1;for(auto& g:calls_[f])visit(g,d+1);colors[f]=2;
        };
        for(auto& f:p_.functions)visit(f.name,0);
    }
};
}
inline void verify(const Program& p,Limits l={}){ir_detail::Checker(p,l).run();}

}

// These are separable implementation headers, re-exported by the common IR
// include so SDK consumers have a single portable entry point.
#include "Wire.hpp"
#include "Eval.hpp"
