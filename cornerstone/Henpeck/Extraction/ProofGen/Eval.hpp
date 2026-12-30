#pragma once
#include "IR.hpp"
#include "IR.hpp"
#include <cstdint>
namespace Henpeck::proofgen {
struct Closure;
struct Value {
    Type type{};
    Integer number{};
    bool boolean{};
    std::string constructor{};
    std::vector<Value> fields{};
    std::shared_ptr<const Closure> closure{};
};
namespace eval_detail { class Evaluator; }
struct Closure {
    Expr lambda;
    std::map<std::string,Value,std::less<>> environment;
    std::function<Value(eval_detail::Evaluator&,std::vector<Value>,std::size_t)> positive_fold{};
};
inline Value numeric_value(Integer n,Type t=nat_type()){Value v;v.type=std::move(t);v.number=std::move(n);return v;}
inline Value boolean_value(bool b){Value v;v.type=bool_type();v.boolean=b;return v;}
inline Value unit_value(){return {};}
inline Value pair_value(Value a,Value b){
    Value v;v.type=pair_type(a.type,b.type);
    v.fields.reserve(2);v.fields.push_back(std::move(a));v.fields.push_back(std::move(b));
    return v;
}
inline Value data_value(Type t,std::string ctor,std::vector<Value> fields={}){Value v;v.type=std::move(t);v.constructor=std::move(ctor);v.fields=std::move(fields);return v;}
inline std::uint64_t word(const Integer& x){
    require(x.sign()>=0&&x.bit_length()<=64,"invalid BV64 value");
    std::uint64_t result=0;
    for(std::size_t i=0;i<64;++i)if(x.test_bit(i))result|=std::uint64_t(1)<<i;
    return result;
}
inline Integer word_integer(std::uint64_t w){return Integer(std::to_string(w));}
inline Integer wrap_word(Integer n){return n%(Integer(1)<<64);}
inline Value eval_primitive(std::string_view op,const Type& t,const std::vector<Value>& v,Budget& b){
    b.tick();
    // This helper is called only after typed IR verification. It also checks
    // arity so direct SDK callers cannot index malformed input.
    auto need=[&](std::size_t n){require(v.size()==n,"primitive evaluation arity mismatch");};
    auto scalar=[&](Integer n){
        if(t.kind==Ty::Nat&&n.sign()<0)n=Integer(0);
        if(t.kind==Ty::BV64)n=wrap_word(std::move(n));
        bounded(n.bit_length()<=b.limits().bits,"IR arithmetic bit limit");return numeric_value(std::move(n),t);
    };
    if(op=="not"){need(1);return boolean_value(!v[0].boolean);}
    if(op=="and"||op=="or"||op=="imp"){
        need(2);return boolean_value(op=="and"?v[0].boolean&&v[1].boolean:op=="or"?v[0].boolean||v[1].boolean:!v[0].boolean||v[1].boolean);
    }
    if(op=="eq"){need(2);return boolean_value(v[0].type.kind==Ty::Unit?true:v[0].type.kind==Ty::Bool?v[0].boolean==v[1].boolean:v[0].number==v[1].number);}
    if(op=="lt"||op=="le"){need(2);return boolean_value(op=="lt"?v[0].number<v[1].number:v[0].number<=v[1].number);}
    if(op=="succ"){need(1);return scalar(v[0].number+Integer(1));}
    if(op=="neg"){need(1);return scalar(-v[0].number);}
    if(op=="bitnot"){need(1);return scalar(word_integer(~word(v[0].number)));}
    need(2);
    if(op=="add")return scalar(v[0].number+v[1].number);
    if(op=="sub")return scalar(v[0].number-v[1].number);
    if(op=="mul"){
        bounded(v[0].number.bit_length()<=b.limits().bits&&v[1].number.bit_length()<=b.limits().bits,
                "IR product operand bit limit");
        return scalar(v[0].number*v[1].number);
    }
    auto x=word(v[0].number),y=word(v[1].number);
    if(op=="bitand")return scalar(word_integer(x&y));
    if(op=="bitor")return scalar(word_integer(x|y));
    if(op=="xor")return scalar(word_integer(x^y));
    if(op=="shl")return scalar(word_integer(y>=64?0:x<<y));
    if(op=="shr")return scalar(word_integer(y>=64?0:x>>y));
    throw Error("unknown primitive in evaluator");
}
namespace eval_detail {
using Env=std::map<std::string,Value,std::less<>>;
class Evaluator {
    const Program& p_;
    Budget budget_;
    void check_depth(std::size_t n){budget_.tick();budget_.depth(n);bounded(n<=512,"IR evaluator recursion bound");}
    void value_node(std::size_t d,std::size_t& nodes){
        check_depth(d);bounded(++nodes<=budget_.limits().nodes,"IR runtime value node limit");
    }
    // By-value SDK results and closure environments contain actual trees.
    // Charge for deep copies before allocation, including duplicated subtrees.
    void charge_value(const Value& v,std::size_t d,std::size_t& nodes){
        value_node(d,nodes);charge_type(v.type,0);
        for(const auto& field:v.fields)charge_value(field,d+1,nodes);
    }
    Value copy_value(const Value& v){
        std::size_t nodes=0;charge_value(v,0,nodes);return v;
    }
    Env copy_environment(const Env& env){
        for(const auto& binding:env){
            std::size_t nodes=0;charge_value(binding.second,0,nodes);
        }
        return env;
    }
    void charge_type(const Type& t,std::size_t d){
        check_depth(d);
        for(const auto& arg:t.args)charge_type(arg,d+1);
    }
    void charge_code(const Expr& e,std::size_t d){
        check_depth(d);charge_type(e.type,d+1);
        for(const auto& child:e.kids)charge_code(child,d+1);
    }
    void validate(const Value& v,const Type& t,std::size_t d,std::size_t& nodes){
        value_node(d,nodes);require(v.type==t,"external argument type mismatch");
        require(!v.closure,"external closure arguments are not portable");
        if(t.kind==Ty::Function)throw Error("external higher-order arguments require a checked program");
        bounded(v.number.bit_length()<=budget_.limits().bits,"input bit limit");
        if(numeric(t)){if(t.kind!=Ty::Int)require(v.number.sign()>=0,"negative natural/word input");if(t.kind==Ty::BV64)require(v.number.bit_length()<=64,"word input overflow");}
        if(t.kind==Ty::Pair){require(v.fields.size()==2&&v.constructor.empty(),"malformed input pair");for(std::size_t i=0;i<2;++i)validate(v.fields[i],t.args[i],d+1,nodes);}
        else if(t.kind==Ty::Data){auto& c=constructor(datatype(p_,t.name),v.constructor);require(c.fields.size()==v.fields.size(),"malformed input constructor");for(std::size_t i=0;i<c.fields.size();++i)validate(v.fields[i],c.fields[i],d+1,nodes);}
        else require(v.fields.empty()&&v.constructor.empty(),"malformed scalar argument");
    }
    Value apply(const Value& v,std::vector<Value> args,std::size_t d){
        check_depth(d);require(v.closure&&v.type.kind==Ty::Function,"not an executable closure");
        require(args.size()+1==v.type.args.size(),"application arity");
        if(v.closure->positive_fold)return v.closure->positive_fold(*this,std::move(args),d+1);
        const auto& e=v.closure->lambda;require(args.size()==e.names.size(),"application arity");
        Env env=copy_environment(v.closure->environment);
        for(std::size_t i=0;i<args.size();++i)env[e.names[i]]=std::move(args[i]);
        return eval(e.kids[0],env,d+1);
    }
    Value fold(const Expr& e,const Value& v,const Env& env,std::size_t d){
        check_depth(d);const auto& data=datatype(p_,v.type.name);
        std::size_t idx=0;while(idx<data.constructors.size()&&data.constructors[idx].name!=v.constructor)++idx;
        require(idx<data.constructors.size(),"invalid constructor in fold");
        const auto& branch=e.kids[idx+1];const auto& ctor=data.constructors[idx];Env local=copy_environment(env);
        for(std::size_t i=0;i<ctor.fields.size();++i)local[branch.names[i]]=copy_value(v.fields[i]);
        std::size_t at=ctor.fields.size();
        if(e.op==Op::Fold)for(std::size_t i=0;i<ctor.fields.size();++i)if(ctor.fields[i]==v.type){
            local[branch.names[at++]]=fold(e,v.fields[i],env,d+1);
        }
        return eval(branch.kids[0],local,d+1);
    }
    Value hypothesis(std::shared_ptr<const Expr> e,const Value& field,const Type& result,
            const std::vector<unsigned>& path,std::size_t at,const Env& env,std::size_t d){
        check_depth(d);
        if(at==path.size())return group_fold(std::move(e),field,env,d+1);
        auto step=path[at];
        if(step<2)return hypothesis(std::move(e),field.fields.at(step),result,path,at+1,env,d+1);
        require(step==2&&field.type.kind==Ty::Function&&result.kind==Ty::Function,"bad positive fold path");
        auto captured=copy_environment(env);auto callable=copy_value(field);
        auto callback=[e,callable=std::move(callable),result,path,at,captured=std::move(captured)]
                (Evaluator& self,std::vector<Value> args,std::size_t next){
            auto value=self.apply(callable,std::move(args),next+1);
            return self.hypothesis(e,value,result.args.back(),path,at+1,captured,next+1);
        };
        Value v;v.type=result;v.closure=std::make_shared<const Closure>(Closure{{},{},std::move(callback)});return v;
    }
    Value group_fold(std::shared_ptr<const Expr> e,const Value& v,const Env& env,std::size_t d){
        check_depth(d);const auto& data=datatype(p_,v.type.name);
        const Expr* group=nullptr;for(std::size_t i=1;i<e->kids.size();++i){budget_.tick();if(e->kids[i].text==v.type.name)group=&e->kids[i];}
        require(group,"group fold family missing");std::size_t idx=0;
        while(idx<data.constructors.size()&&data.constructors[idx].name!=v.constructor){budget_.tick();++idx;}
        require(idx<data.constructors.size(),"unknown group fold constructor");
        const auto& branch=group->kids[idx];const auto& ctor=data.constructors[idx];auto results=fold_results(*e);
        auto local=copy_environment(env);std::size_t at=0;
        for(const auto& f:v.fields)local[branch.names[at++]]=copy_value(f);
        for(std::size_t i=0;i<ctor.fields.size();++i)for(const auto& h:fold_hypotheses(ctor.fields[i],results,budget_))
            local[branch.names[at++]]=hypothesis(e,v.fields[i],h.type,h.path,0,env,d+1);
        return eval(branch.kids[0],local,d+1);
    }
    Value call(const Function& f,std::vector<Value> args,std::size_t d){
        check_depth(d);require(args.size()==f.params.size(),"call argument count");
        Env env;for(std::size_t i=0;i<args.size();++i)env.emplace(f.params[i].name,std::move(args[i]));return eval(f.body,env,d+1);
    }
    Value eval(const Expr& e,const Env& env,std::size_t d){
        check_depth(d);
        auto at=[&](std::size_t i){return eval(e.kids[i],env,d+1);};
        auto each=[&](){std::vector<Value> out;for(auto& k:e.kids)out.push_back(eval(k,env,d+1));return out;};
        switch(e.op){
            case Op::Unit:return unit_value();
            case Op::Bool:return boolean_value(e.text=="true");
            case Op::Number:return numeric_value(literal(e.text,e.type,budget_.limits()),e.type);
            case Op::Var:{auto it=env.find(e.text);require(it!=env.end(),"runtime variable missing");return copy_value(it->second);}
            case Op::Let:{auto bound_value=at(0);Env local=copy_environment(env);local[e.text]=std::move(bound_value);return eval(e.kids[1],local,d+1);}
            case Op::Lambda:{
                charge_code(e,0);auto captured=copy_environment(env);
                Value v;v.type=e.type;v.closure=std::make_shared<const Closure>(Closure{e,std::move(captured)});return v;
            }
            case Op::Apply:{auto all=each();auto closure=std::move(all.front());all.erase(all.begin());return apply(closure,std::move(all),d+1);}
            case Op::Call:return call(function(p_,e.text),each(),d+1);
            case Op::Pair:{auto a=at(0),b=at(1);return pair_value(std::move(a),std::move(b));}
            case Op::First:case Op::Second:{
                auto pair=at(0);return std::move(pair.fields[e.op==Op::First?0:1]);
            }
            case Op::If:return at(0).boolean?at(1):at(2);
            case Op::Prim:return eval_primitive(e.text,e.type,each(),budget_);
            case Op::NatRec:{
                auto n=at(0).number;auto result=at(1),step=at(2);
                for(Integer i(0);i<n;i+=Integer(1)){
                    budget_.tick();std::vector<Value> args;
                    args.reserve(2);args.push_back(numeric_value(i));args.push_back(std::move(result));
                    result=apply(step,std::move(args),d+1);
                }
                return result;}
            case Op::Construct:return data_value(e.type,e.text,each());
            case Op::Match:case Op::Fold:return fold(e,at(0),env,d+1);
            case Op::GroupFold:{charge_code(e,0);auto subject=at(0);return group_fold(std::make_shared<const Expr>(e),subject,env,d+1);}
            default:throw Error("nonexecutable opcode");
        }
    }
public:
    Evaluator(const Program& p,Limits l):p_(p),budget_(l){}
    Value run(const std::vector<Value>& args){
        const auto& f=entry(p_);require(f.params.size()==args.size(),"entry arity mismatch");
        std::size_t nodes=0;
        for(std::size_t i=0;i<args.size();++i)validate(args[i],f.params[i].type,0,nodes);
        auto result=call(f,args,0);
        nodes=0;charge_value(result,0,nodes);
        return result;
    }
};
}
inline Value evaluate(const Program& p,const std::vector<Value>& args={},Limits l={}){verify(p,l);return eval_detail::Evaluator(p,l).run(args);}
inline std::string show(const Value& v){
    if(numeric(v.type))return v.number.to_string();
    if(v.type.kind==Ty::Bool)return v.boolean?"true":"false";
    if(v.type.kind==Ty::Unit)return "()";
    if(v.type.kind==Ty::Function)return "<closure>";
    std::string out=v.type.kind==Ty::Data?v.constructor+"(":"(";
    for(std::size_t i=0;i<v.fields.size();++i){if(i)out+=", ";out+=show(v.fields[i]);}
    return out+")";
}
}
