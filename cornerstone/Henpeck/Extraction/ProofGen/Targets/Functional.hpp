#pragma once
#include "../IR.hpp"
#include <algorithm>

namespace Henpeck::proofgen {
inline bool is_functional_target(std::string_view target) {
    return target=="ocaml"||target=="sml"||target=="scheme"||target=="haskell";
}
namespace functional_detail {
enum class Dialect { OCaml, SML, Scheme, Haskell };
inline Dialect dialect(std::string_view target) {
    if(target=="ocaml")return Dialect::OCaml;
    if(target=="sml")return Dialect::SML;
    if(target=="scheme")return Dialect::Scheme;
    if(target=="haskell")return Dialect::Haskell;
    throw Error("unknown functional ProofGen target");
}
inline std::string join(const std::vector<std::string>& values,std::string_view sep) {
    std::string out;
    for(std::size_t n=0;n<values.size();++n){if(n)out+=sep;out+=values[n];}
    return out;
}
inline std::string par(std::string s){return "("+std::move(s)+")";}
using Env=std::map<std::string,std::string,std::less<>>;
class Emitter {
    const Program& p_;
    Dialect d_;
    Limits limits_;
    std::size_t fresh_{};
    bool ml()const{return d_==Dialect::OCaml||d_==Dialect::SML;}
    bool scheme()const{return d_==Dialect::Scheme;}
    bool hs()const{return d_==Dialect::Haskell;}
    bool ocaml()const{return d_==Dialect::OCaml;}
    std::string fresh(std::string_view prefix="v"){return (scheme()?"pg-":"pg_")+std::string(prefix)+(scheme()?"-":"_")+std::to_string(fresh_++);}
    std::size_t datatype_index(std::string_view name)const {
        for(std::size_t n=0;n<p_.data.size();++n)if(p_.data[n].name==name)return n;
        throw Error("unknown functional datatype");
    }
    std::size_t constructor_index(std::size_t d,std::string_view name)const {
        for(std::size_t n=0;n<p_.data[d].constructors.size();++n)if(p_.data[d].constructors[n].name==name)return n;
        throw Error("unknown functional constructor");
    }
    std::string data_name(std::string_view name)const {
        return (hs()?"PG_D":"pg_d")+std::to_string(datatype_index(name));
    }
    std::string ctor_name(std::string_view data,std::string_view ctor)const {
        auto n=datatype_index(data), m=constructor_index(n,ctor);
        // Legal constructor identifiers in all three statically typed targets.
        return "PGC_"+std::to_string(n)+"_"+std::to_string(m);
    }
    std::string tag(std::string_view data,std::string_view ctor)const {
        auto n=datatype_index(data),m=constructor_index(n,ctor);
        // Tags are global across datatypes and do not depend on source identifiers.
        std::size_t result=m;
        for(std::size_t i=0;i<n;++i)result+=p_.data[i].constructors.size();
        return std::to_string(result);
    }
    std::string fn_name(std::string_view name)const {
        for(std::size_t n=0;n<p_.functions.size();++n)if(p_.functions[n].name==name)
            return (scheme()?"pg-f-":"pg_f_")+std::to_string(n);
        throw Error("unknown functional function");
    }
    std::string type(const Type& t)const {
        switch(t.kind){
        case Ty::Unit:return hs()?"()":"unit";
        case Ty::Bool:return hs()?"Bool":"bool";
        case Ty::Nat:case Ty::Int:case Ty::BV64:
            return hs()?"Integer":ocaml()?"Z.t":"IntInf.int";
        case Ty::Data:return data_name(t.name);
        case Ty::Pair:return par(type(t.args[0])+(hs()?", ":" * ")+type(t.args[1]));
        case Ty::Function:{
            std::vector<std::string> ts;for(auto& x:t.args)ts.push_back(type(x));
            if(ts.size()==1)ts.insert(ts.begin(),hs()?"()":"unit");
            return par(join(ts," -> "));}
        }
        throw Error("unsupported functional type");
    }
    std::string number_expr(std::string text) const {
        if(ocaml())return "(Z.of_string \""+text+"\")";
        if(d_==Dialect::SML){
            if(text.front()=='-')text[0]='~';
            return par(text+" : IntInf.int");
        }
        if(hs())return par(text+" :: Integer");
        return text;
    }
    std::string unit_expr()const{return scheme()?"'()":"()";}
    std::string bool_expr(bool b)const {
        if(scheme())return b?"#t":"#f";
        if(hs())return b?"True":"False";
        return b?"true":"false";
    }
    std::string app(std::string_view f,const std::vector<std::string>& xs,bool thunk=true)const {
        if(scheme()){
            std::string s(f);for(auto& x:xs)s+=" "+x;return par(std::move(s));
        }
        std::string s(f);
        for(auto& x:xs)s+=" "+par(x);
        if(xs.empty()&&thunk)s+=" ()";
        return par(std::move(s));
    }
    std::string seq_app(std::string_view f,const std::vector<std::string>& xs)const {
        if(d_==Dialect::SML){
            return par(std::string(f)+par(join(xs,", ")));
        }
        return app(f,xs,false);
    }
    std::string infix(std::string_view name,std::string a,std::string b)const {
        return scheme()?app(name,{a,b}):par(par(a)+" "+std::string(name)+" "+par(b));
    }
    std::string let_prefix(const std::string& name,const std::string& init)const {
        if(scheme())return "(let (("+name+" "+init+")) ";
        if(hs()){
            // Each IR value is built from already evaluated children. Forcing
            // the outer constructor here also evaluates its IR computation;
            // a lambda is already a value and its body stays suspended.
            return "(let "+name+" = "+init+" in "+name+" `seq` ";
        }
        if(ocaml())return "(let "+name+" = "+init+" in ";
        return "(let val "+name+" = "+init+" in ";
    }
    std::string_view let_suffix()const{return d_==Dialect::SML?" end)":")";}
    std::string let(const std::string& name,const std::string& init,const std::string& body)const {
        auto out=let_prefix(name,init);
        out+=body;
        out+=let_suffix();
        return out;
    }
    std::string conditional(std::string condition,std::string yes,std::string no)const {
        if(scheme())return "(if "+condition+" "+yes+" "+no+")";
        return "(if "+condition+" then "+yes+" else "+no+")";
    }
    std::string named_runtime(std::string_view n)const {
        std::string s=scheme()?"pg-":"pg_";s+=n;
        if(scheme())std::replace(s.begin(),s.end(),'_','-');
        return s;
    }
    std::string numeric_binary(std::string_view op,const std::vector<std::string>& a)const {
        if(ocaml()){
            return app(op=="+"?"Z.add":op=="-"?"Z.sub":"Z.mul",a,false);
        }
        if(d_==Dialect::SML){
            return seq_app(op=="+"?"IntInf.+":op=="-"?"IntInf.-":"IntInf.*",a);
        }
        return infix(op,a[0],a[1]);
    }
    std::string primitive(const Expr& e,const std::vector<std::string>& a)const {
        const auto& op=e.text;
        if(op=="not")return app("not",a,false);
        if(op=="and"||op=="or"||op=="imp"){
            auto lhs=op=="imp"?app("not",{a[0]},false):a[0];
            std::string tok;
            if(scheme())tok=op=="and"?"and":"or";
            else if(d_==Dialect::SML)tok=op=="and"?"andalso":"orelse";
            else tok=op=="and"?"&&":"||";
            return infix(tok,std::move(lhs),a[1]);
        }
        if(op=="eq"||op=="lt"||op=="le"){
            if(scheme()){
                auto tok=op=="eq"?(numeric(e.kids[0].type)?"=":"equal?"):op=="lt"?"<":"<=";
                return app(tok,a);
            }
            if(ocaml()&&numeric(e.kids[0].type)){
                return app(op=="eq"?"Z.equal":op=="lt"?"Z.lt":"Z.leq",a,false);
            }
            if(d_==Dialect::SML&&numeric(e.kids[0].type)&&op!="eq"){
                return seq_app(op=="lt"?"IntInf.<":"IntInf.<=",a);
            }
            return infix(op=="eq"?(hs()?"==":"="):op=="lt"?"<":"<=",a[0],a[1]);
        }
        if(op=="shl"||op=="shr"||op=="bitand"||op=="bitor"||op=="xor"||op=="bitnot"){
            return app(named_runtime(op),a);
        }
        std::string n;
        if(op=="succ")n=numeric_binary("+",{a[0],number_expr("1")});
        else if(op=="neg"){
            if(ocaml())n=app("Z.neg",a,false);
            else if(d_==Dialect::SML)n=seq_app("IntInf.~",a);
            else if(hs())n=app("negate",a,false);
            else n=app("-",a);
        } else if(op=="add"||op=="sub"||op=="mul"){
            n=numeric_binary(op=="add"?"+":op=="sub"?"-":"*",a);
        } else throw Error("unsupported functional primitive "+op);
        if(e.type.kind==Ty::Nat&&op=="sub")return app(named_runtime("nat_clamp"),{n});
        if(e.type.kind==Ty::BV64)return app(named_runtime("word"),{n});
        return n;
    }
    std::string lambda(const Expr& e,Env env){
        std::vector<std::string> vars;
        for(std::size_t i=0;i<e.names.size();++i){
            auto v=fresh();env[e.names[i]]=v;
            if(ml())v=par(v+" : "+type(e.type.args[i]));
            vars.push_back(std::move(v));
        }
        if(vars.empty()&&!scheme())vars.push_back("()");
        auto body=expression(e.kids[0],env);
        if(scheme())return "(lambda ("+join(vars," ")+") "+body+")";
        if(ocaml())return "(fun "+join(vars," ")+" -> "+body+")";
        if(hs())return "(\\"+join(vars," ")+" -> "+body+")";
        // SML's fn binds one pattern: nest curried lambdas.
        for(auto i=vars.rbegin();i!=vars.rend();++i)body="(fn "+*i+" => "+body+")";
        return body;
    }
    std::string construct(const Expr& e,const std::vector<std::string>& a)const {
        if(scheme()){
            std::vector<std::string> xs{tag(e.type.name,e.text)};
            xs.insert(xs.end(),a.begin(),a.end());return app("vector",xs,false);
        }
        auto name=ctor_name(e.type.name,e.text);
        if(a.empty())return name;
        if(hs())return app(name,a,false);
        return par(name+" "+par(join(a,", ")));
    }
    std::string case_pattern(const std::string& data,const Constructor& c,const std::vector<std::string>& vars)const {
        auto ctor=ctor_name(data,c.name);
        if(vars.empty())return ctor;
        if(hs())return ctor+" "+join(vars," ");
        return ctor+" "+par(join(vars,", "));
    }
    std::string hypothesis_expr(const Type& field,const FoldHypothesis& h,std::size_t at,const std::string& value,
            const std::map<std::string,std::string>& group){
        if(at==h.path.size())return app(group.at(field.name),{value});
        auto step=h.path[at];
        if(step<2){auto projection=operation(Expr{step==0?Op::First:Op::Second},{value});
            return hypothesis_expr(field.args[step],h,at+1,projection,group);}
        std::vector<std::string> vars,binders;
        for(std::size_t i=0;i+1<field.args.size();++i){auto n=fresh();vars.push_back(n);binders.push_back(ml()?par(n+" : "+type(field.args[i])):n);}
        auto applied=app(value,vars);auto v=fresh();
        auto body=let(v,applied,hypothesis_expr(field.args.back(),h,at+1,v,group));
        if(scheme())return "(lambda ("+join(binders," ")+") "+body+")";
        if(binders.empty())binders.push_back("()");
        if(ocaml())return "(fun "+join(binders," ")+" -> "+body+")";
        if(hs())return "(\\"+join(binders," ")+" -> "+body+")";
        for(auto i=binders.rbegin();i!=binders.rend();++i)body="(fn "+*i+" => "+body+")";
        return body;
    }
    std::string case_expr(const Expr& e,const Env& env,const std::string& subject,const std::string& rec,const std::map<std::string,std::string>* group=nullptr,const FoldResults* results=nullptr){
        auto t=e.kids[0].type;
        auto& datatype=proofgen::datatype(p_,t.name);
        std::vector<std::string> arms;
        for(std::size_t i=0;i<datatype.constructors.size();++i){
            const auto& ctor=datatype.constructors[i];auto& b=e.kids[i+1];
            Env scope=env;std::vector<std::string> binders;std::vector<std::pair<std::string,std::string>> lets;
            for(std::size_t j=0;j<ctor.fields.size();++j){
                auto n=fresh();scope[b.names[j]]=n;
                if(scheme())lets.emplace_back(n,app("vector-ref",{subject,std::to_string(j+1)}));
                binders.push_back(std::move(n));
            }
            if(group){
                Budget budget(limits_);std::size_t ro=ctor.fields.size();
                for(std::size_t j=0;j<ctor.fields.size();++j)for(const auto& h:fold_hypotheses(ctor.fields[j],*results,budget)){
                    auto n=fresh();scope[b.names[ro++]]=n;lets.emplace_back(n,hypothesis_expr(ctor.fields[j],h,0,binders[j],*group));}
            }else if(!rec.empty()){
                std::size_t ro=ctor.fields.size();
                for(std::size_t j=0;j<ctor.fields.size();++j)if(ctor.fields[j]==t){
                    auto n=fresh();scope[b.names[ro++]]=n;lets.emplace_back(n,app(rec,{binders[j]}));
                }
            }
            std::string body;
            for(const auto& [name,init]:lets)body+=let_prefix(name,init);
            body+=expression(b.kids[0],scope);
            for(std::size_t n=0;n<lets.size();++n)body+=let_suffix();
            if(scheme())arms.push_back("("+app("=",{app("vector-ref",{subject,"0"}),tag(t.name,ctor.name)})+" "+body+")");
            else arms.push_back(case_pattern(t.name,ctor,binders)+(d_==Dialect::SML?" => ":" -> ")+body);
        }
        if(scheme()){
            arms.push_back("(else (error \"ProofGen invalid constructor tag\"))");
            return "(cond "+join(arms," ")+")";
        }
        if(ocaml())return "(match "+subject+" with | "+join(arms," | ")+")";
        if(hs())return "(case "+subject+" of { "+join(arms,"; ")+" })";
        return "(case "+subject+" of "+join(arms," | ")+")";
    }
    std::string match(const Expr& e,const Env& env){
        auto value=expression(e.kids[0],env);
        auto subject=fresh("x");
        if(e.op==Op::Match)return let(subject,value,case_expr(e,env,subject,{}));
        auto rec=fresh("fold");auto body=case_expr(e,env,subject,rec);
        auto call=app(rec,{value});
        if(scheme())return "(letrec (("+rec+" (lambda ("+subject+") "+body+"))) "+call+")";
        if(ocaml())return "(let rec "+rec+" ("+subject+" : "+type(e.kids[0].type)+") : "+type(e.type)+" = "+body+" in "+call+")";
        if(hs())return "(let "+rec+" "+subject+" = "+body+" in "+call+")";
        return "(let fun "+rec+" ("+subject+" : "+type(e.kids[0].type)+") : "+type(e.type)+" = "+body+" in "+call+" end)";
    }
    std::string grouped(const Expr& e,const Env& env){
        auto results=fold_results(e);std::map<std::string,std::string> group;
        for(const auto& x:results)group.emplace(x.first,fresh("fold"));
        std::vector<std::string> methods;
        for(std::size_t i=1;i<e.kids.size();++i){const auto& g=e.kids[i];auto subject=fresh("x");auto rec=group.at(g.text);
            auto t=data_type(g.text);Expr branch{Op::Fold,g.type,{}, {variable(subject,t)}};
            branch.kids.insert(branch.kids.end(),g.kids.begin(),g.kids.end());
            auto body=case_expr(branch,env,subject,{},&group,&results);
            if(scheme())methods.push_back("("+rec+" (lambda ("+subject+") "+body+"))");
            else if(hs())methods.push_back(rec+" "+subject+" = "+body);
            else methods.push_back(rec+" ("+subject+" : "+type(t)+") : "+type(g.type)+" = "+body);
        }
        auto subject=fresh("subject"),value=expression(e.kids[0],env);auto call=app(group.at(e.kids[0].type.name),{subject});
        if(scheme())return let(subject,value,"(letrec ("+join(methods," ")+") "+call+")");
        if(hs())return let(subject,value,"(let { "+join(methods,"; ")+" } in "+call+")");
        return let(subject,value,"(let "+std::string(ocaml()?"rec ":"fun ")+join(methods," and ")+" in "+call+(ocaml()?")":" end)"));
    }
    std::string expression(const Expr& e,const Env& env){
        switch(e.op){
        case Op::Unit:return unit_expr();
        case Op::Bool:return bool_expr(e.text=="true");
        case Op::Number:return number_expr(e.text);
        case Op::Var:return env.at(e.text);
        case Op::Let:{
            auto init=expression(e.kids[0],env);auto n=fresh();Env scope=env;scope[e.text]=n;
            return let(n,init,expression(e.kids[1],scope));}
        case Op::Lambda:return lambda(e,env);
        case Op::Match:case Op::Fold:return match(e,env);
        case Op::GroupFold:return grouped(e,env);
        case Op::If:{
            auto condition=expression(e.kids[0],env);
            auto yes=expression(e.kids[1],env);
            auto no=expression(e.kids[2],env);
            return conditional(std::move(condition),std::move(yes),std::move(no));}
        case Op::Branch:throw Error("functional branch outside match");
        default:break;
        }
        // IR evaluates operands left-to-right before the operation. Nested
        // single bindings specify that order even in OCaml and Scheme; they
        // also ensure Haskell evaluates operands whose value is discarded.
        std::vector<std::string> args;
        std::string body;
        for(const auto& child:e.kids){
            auto init=expression(child,env);
            args.push_back(fresh("arg"));
            body+=let_prefix(args.back(),init);
        }
        body+=operation(e,args);
        for(std::size_t n=0;n<args.size();++n)body+=let_suffix();
        return body;
    }
    std::string operation(const Expr& e,const std::vector<std::string>& a)const {
        switch(e.op){
        case Op::Apply:return app(a.front(),std::vector<std::string>(a.begin()+1,a.end()));
        case Op::Call:return app(fn_name(e.text),a);
        case Op::Pair:return scheme()?app("cons",a):par(join(a,", "));
        case Op::First:case Op::Second:{
            bool first=e.op==Op::First;
            if(scheme())return app(first?"car":"cdr",a);
            if(d_==Dialect::SML)return app(first?"#1":"#2",a,false);
            return app(first?"fst":"snd",a,false);}
        case Op::Prim:return primitive(e,a);
        case Op::NatRec:return app(named_runtime("natrec"),a);
        case Op::Construct:return construct(e,a);
        default:throw Error("unsupported functional expression");
        }
    }
    std::string declarations() const {
        std::string out;
        if(scheme())return out;
        bool mutual=false;
        for(const auto& d:p_.data){std::function<void(const Type&)> visit=[&](const Type& t){if(t.kind==Ty::Data&&t.name!=d.name)mutual=true;for(const auto& a:t.args)visit(a);};
            for(const auto& c:d.constructors)for(const auto& t:c.fields)visit(t);}
        for(std::size_t n=0;n<p_.data.size();++n){
            auto& dt=p_.data[n];
            std::vector<std::string> ctors;
            for(auto& c:dt.constructors){
                auto name=ctor_name(dt.name,c.name);
                std::vector<std::string> fields;
                for(auto& t:c.fields)fields.push_back(type(t));
                if(!fields.empty()){
                    if(hs())name+=" "+join(fields," ");
                    else name+=" of "+join(fields," * ");
                }
                ctors.push_back(std::move(name));
            }
            out+=(hs()?"data ":mutual&&n?"and ":ocaml()?"type ":"datatype ")+data_name(dt.name)+" = "+join(ctors," | ")+"\n";
        }
        return out;
    }
    std::string functions(){
        std::string out;
        for(auto& f:p_.functions){
            Env scope;std::vector<std::string> params;
            for(auto& a:f.params){
                auto n=fresh();scope[a.name]=n;
                params.push_back(ml()?par(n+" : "+type(a.type)):n);
            }
            auto name=fn_name(f.name),body=expression(f.body,scope);
            if(params.empty()&&!scheme())params.push_back("()");
            if(scheme()){
                std::string args=name;
                if(!params.empty())args+=" "+join(params," ");
                out+="(define ("+args+") "+body+")\n";
            } else if(ocaml()){
                out+=(out.empty()?"let rec ":"and ")+name+" "+join(params," ")+" : "+type(f.result)+" = "+body+"\n";
            } else if(d_==Dialect::SML){
                out+=(out.empty()?"fun ":"and ")+name+" "+join(params," ")+" : "+type(f.result)+" = "+body+"\n";
            } else {
                std::vector<Type> ts;for(auto& a:f.params)ts.push_back(a.type);
                out+=name+" :: "+type(function_type(ts,f.result))+"\n";
                out+=name+" "+join(params," ")+" = "+body+"\n";
            }
        }
        auto name=fn_name(p_.entry);
        if(scheme())out+="(define proofgen_entry "+name+")\n";
        else if(ocaml())out+="let proofgen_entry = "+name+"\n";
        else if(d_==Dialect::SML)out+="val proofgen_entry = "+name+"\n";
        else {
            const auto& f=entry(p_);
            std::vector<Type> params;
            for(const auto& arg:f.params)params.push_back(arg.type);
            out+="proofgen_entry :: "+type(function_type(std::move(params),f.result))+"\n";
            out+="proofgen_entry = "+name+"\n";
        }
        return out;
    }
    std::string runtime()const;
public:
    Emitter(const Program& p,Dialect d,Limits l):p_(p),d_(d),limits_(l){}
    std::string run(){
        verify(p_,limits_);
        auto out=runtime()+declarations()+functions();
        bounded(out.size()<=limits_.bytes,"functional source byte limit");
        return out;
    }
};
inline std::string Emitter::runtime()const {
    if(ocaml())return R"PG((* ProofGen OCaml target. Requires Zarith.
   ABI: Nat is nonnegative Z.t; BV64 is Z.t in [0,2^64).
   Constructors use PGC_<datatype ordinal>_<constructor ordinal>. *)
let pg_mask = Z.of_string "18446744073709551615"
let pg_word x = Z.logand x pg_mask
let pg_nat_clamp x = if Z.sign x < 0 then Z.zero else x
let pg_bitand a b = Z.logand a b
let pg_bitor a b = Z.logor a b
let pg_xor a b = Z.logxor a b
let pg_bitnot a = pg_word (Z.lognot a)
let pg_shl a n = if Z.geq n (Z.of_int 64) then Z.zero else pg_word (Z.shift_left a (Z.to_int n))
let pg_shr a n = if Z.geq n (Z.of_int 64) then Z.zero else Z.shift_right a (Z.to_int n)
let pg_natrec n b s =
  if Z.sign n < 0 then invalid_arg "ProofGen Nat argument" else
  let rec loop i acc = if Z.equal i n then acc else loop (Z.succ i) (s i acc) in
  loop Z.zero b
)PG";
    if(d_==Dialect::SML)return R"PG((* ProofGen Standard ML target. Requires Basis IntInf.
   ABI: Nat is nonnegative IntInf.int; BV64 in [0,2^64).
   Constructors use PGC_<datatype ordinal>_<constructor ordinal>. *)
val pg_modulus : IntInf.int = 18446744073709551616
fun pg_word (x : IntInf.int) = IntInf.mod(x, pg_modulus)
fun pg_nat_clamp (x : IntInf.int) = if x < 0 then (0 : IntInf.int) else x
fun pg_bitand (a : IntInf.int) b = IntInf.andb(a,b)
fun pg_bitor (a : IntInf.int) b = IntInf.orb(a,b)
fun pg_xor (a : IntInf.int) b = IntInf.xorb(a,b)
fun pg_bitnot (a : IntInf.int) = pg_word(IntInf.notb a)
fun pg_shl (a : IntInf.int) (n : IntInf.int) =
  if n >= 64 then (0 : IntInf.int) else pg_word(IntInf.*(a,IntInf.pow(2,IntInf.toInt n)))
fun pg_shr (a : IntInf.int) (n : IntInf.int) =
  if n >= 64 then (0 : IntInf.int) else IntInf.div(a,IntInf.pow(2,IntInf.toInt n))
fun pg_natrec (n : IntInf.int) b s =
  if n < 0 then raise Domain else
  let fun loop (i : IntInf.int) acc = if i = n then acc else loop (i+1) (s i acc)
  in loop 0 b end
)PG";
    if(hs())return R"PG(-- ProofGen Haskell target. Uses Integer and Data.Bits from base.
-- ABI: Nat nonnegative, BV64 in [0,2^64).
-- Constructors use PGC_<datatype ordinal>_<constructor ordinal>.
module ProofGen where
import Data.Bits ((.&.), (.|.), xor, complement, shiftL, shiftR)
pg_modulus :: Integer
pg_modulus = 18446744073709551616
pg_word :: Integer -> Integer
pg_word x = x `mod` pg_modulus
pg_nat_clamp :: Integer -> Integer
pg_nat_clamp x = max 0 x
pg_bitand, pg_bitor, pg_xor, pg_shl, pg_shr :: Integer -> Integer -> Integer
pg_bitand a b = a .&. b
pg_bitor a b = a .|. b
pg_xor = xor
pg_bitnot :: Integer -> Integer
pg_bitnot a = pg_word (complement a)
pg_shl a n = if n >= 64 then 0 else pg_word (shiftL a (fromInteger n))
pg_shr a n = if n >= 64 then 0 else shiftR a (fromInteger n)
pg_natrec :: Integer -> a -> (Integer -> a -> a) -> a
pg_natrec n b s =
  if n < 0 then error "ProofGen Nat argument" else
  let loop i acc = if i == n then acc
                   else let next = s i acc in next `seq` loop (i+1) next
  in loop 0 b
)PG";
    return R"PG(; ProofGen Scheme target. R7RS exact integers.
; ABI: Nat nonnegative, BV64 in [0,2^64).
; Pair is a cons; ADT is a vector of global constructor ordinal followed by fields.
(import (scheme base))
(define pg-modulus 18446744073709551616)
(define (pg-word x) (modulo x pg-modulus))
(define (pg-nat-clamp x) (max 0 x))
(define (pg-bitwise a b f)
  (let loop ((x a) (y b) (power 1) (acc 0) (remaining 64))
    (if (= remaining 0) acc
        (loop (quotient x 2) (quotient y 2) (* 2 power)
              (+ acc (* power (f (modulo x 2) (modulo y 2))))
              (- remaining 1)))))
(define (pg-bitand a b) (pg-bitwise a b (lambda (x y) (* x y))))
(define (pg-bitor a b) (pg-bitwise a b max))
(define (pg-xor a b) (pg-bitwise a b (lambda (x y) (modulo (+ x y) 2))))
(define (pg-bitnot a) (- (- pg-modulus 1) a))
(define (pg-shl a n) (if (>= n 64) 0 (pg-word (* a (expt 2 n)))))
(define (pg-shr a n) (if (>= n 64) 0 (quotient a (expt 2 n))))
(define (pg-natrec n b s)
  (if (< n 0) (error "ProofGen Nat argument")
      (let loop ((i 0) (acc b))
        (if (= i n) acc (loop (+ i 1) (s i acc))))))
)PG";
}
} // namespace functional_detail
inline std::string emit_functional(const Program& p,std::string_view target,Limits l={}){
    return functional_detail::Emitter(p,functional_detail::dialect(target),l).run();
}
} // namespace Henpeck::proofgen
