#pragma once
#include "IR.hpp"
#include <cstdint>

namespace Henpeck::proofgen {
enum class RewriteRule {
    Constant, Projection, Conditional, EqualBranches, Let, Beta, Identity,
    Match, Fold, NatZero, NatSuccessor, Inline, PairEta, BooleanConditional
};
enum class PassKind { Scalars, Products, Control, Substitution, Datatypes, Recursion, Inline };
inline bool permits(PassKind p,RewriteRule r){
    switch(p){
    case PassKind::Scalars:return r==RewriteRule::Constant||r==RewriteRule::Identity;
    case PassKind::Products:return r==RewriteRule::Projection||r==RewriteRule::PairEta;
    case PassKind::Control:return r==RewriteRule::Conditional||r==RewriteRule::EqualBranches||
        r==RewriteRule::BooleanConditional;
    case PassKind::Substitution:return r==RewriteRule::Let||r==RewriteRule::Beta;
    case PassKind::Datatypes:return r==RewriteRule::Match||r==RewriteRule::Fold;
    case PassKind::Recursion:return r==RewriteRule::NatZero||r==RewriteRule::NatSuccessor;
    case PassKind::Inline:return r==RewriteRule::Inline;
    }
    return false;
}
namespace rewrite_detail {
// Account for types and strings before constructing expanded syntax. The
// canonical serializer subsequently accounts for framing/whole-program size.
class CopyBudget {
    Budget& budget_;
    std::size_t nodes_{}, bytes_{};
    void bytes(std::size_t n){
        bounded(n<=budget_.limits().bytes-bytes_,"rewrite byte expansion limit");bytes_+=n;
    }
    void node(std::size_t depth){
        budget_.tick();budget_.depth(depth);
        bounded(depth<=512&&++nodes_<=budget_.limits().nodes,"rewrite structural expansion limit");
    }
    void type(const Type& t,std::size_t depth){
        node(depth);bytes(t.name.size());for(auto& a:t.args)type(a,depth+1);
    }
public:
    explicit CopyBudget(Budget& budget):budget_(budget){}
    void name(const std::string& value){budget_.tick();bytes(value.size());}
    void signature_type(const Type& value){type(value,0);}
    void header(const Expr& e,std::size_t depth){
        node(depth);type(e.type,depth);bytes(e.text.size());for(auto& n:e.names)name(n);
    }
    void tree(const Expr& e,std::size_t depth=0){
        header(e,depth);for(auto& k:e.kids)tree(k,depth+1);
    }
};
// All operations are pure and total in the checked IR, so eliminating unused
// computations preserves denotation (not cost or interpreter budget behavior).
inline std::uint64_t word(const Integer& i){
    std::uint64_t r=0;for(unsigned b=0;b<64;++b)if(i.test_bit(b))r|=std::uint64_t{1}<<b;return r;
}
inline bool is_number(const Expr& e,const char* s){return e.op==Op::Number&&e.text==s;}
inline bool is_bool(const Expr& e,bool b){return e.op==Op::Bool&&e.text==(b?"true":"false");}
inline std::optional<Expr> constant(const Expr& e,Budget& budget){
    if(e.op!=Op::Prim)return {};
    for(const auto& k:e.kids)if(k.op!=Op::Number&&k.op!=Op::Bool&&k.op!=Op::Unit)return {};
    const auto& a=e.kids[0];auto& op=e.text;
    if(op=="eq")return boolean(a==e.kids[1]);
    if(a.op==Op::Bool){
        bool x=is_bool(a,true);
        if(op=="not")return boolean(!x);
        bool y=is_bool(e.kids[1],true);
        if(op=="and")return boolean(x&&y);
        if(op=="or")return boolean(x||y);
        if(op=="imp")return boolean(!x||y);
        return {};
    }
    if(a.op!=Op::Number)return {};
    Integer x=literal(a.text,a.type,budget.limits()),y;
    if(e.kids.size()>1)y=literal(e.kids[1].text,e.kids[1].type,budget.limits());
    if(op=="lt")return boolean(x<y);
    if(op=="le")return boolean(x<=y);
    if(a.type.kind==Ty::BV64){
        auto u=word(x),v=word(y);
        auto word_expr=[&](std::uint64_t value)->std::optional<Expr>{
            auto n=Integer(std::to_string(value));
            if(n.bit_length()>budget.limits().bits)return {};
            return number(std::move(n),bv64_type());
        };
        if(op=="add")return word_expr(u+v);
        if(op=="sub")return word_expr(u-v);
        if(op=="mul")return word_expr(u*v);
        if(op=="neg")return word_expr(std::uint64_t{0}-u);
        if(op=="bitnot")return word_expr(~u);
        if(op=="bitand")return word_expr(u&v);
        if(op=="bitor")return word_expr(u|v);
        if(op=="xor")return word_expr(u^v);
        if(op=="shl")return word_expr(v>=64?0:u<<v);
        if(op=="shr")return word_expr(v>=64?0:u>>v);
        return {};
    }
    Integer n;
    if(op=="add")n=x+y;
    else if(op=="sub")n=(a.type.kind==Ty::Nat&&x<y)?Integer(0):x-y;
    else if(op=="mul"){
        const auto xb=x.bit_length(),yb=y.bit_length();
        if(xb&&yb&&xb-1>budget.limits().bits-yb)return {};
        n=x*y;
    }else if(op=="neg")n=-x;
    else if(op=="succ")n=x+Integer(1);
    else return {};
    if(n.bit_length()>budget.limits().bits)return {};
    return number(n,e.type);
}
inline std::optional<Expr> identity(const Expr& e){
    if(e.op!=Op::Prim)return {};
    const auto& a=e.kids[0];const auto& op=e.text;
    if(op=="not"&&a.op==Op::Prim&&a.text=="not")return a.kids[0];
    if(e.kids.size()!=2)return {};
    const auto& b=e.kids[1];
    if(op=="add"){if(is_number(a,"0"))return b;if(is_number(b,"0"))return a;}
    if(op=="sub"){if(is_number(b,"0"))return a;if(a==b)return number(Integer(0),e.type);}
    if(op=="mul"){if(is_number(a,"1"))return b;if(is_number(b,"1"))return a;
        if(is_number(a,"0")||is_number(b,"0"))return number(Integer(0),e.type);}
    if(op=="eq"&&a==b)return boolean(true);
    if(op=="and"){if(is_bool(a,true))return b;if(is_bool(b,true))return a;
        if(is_bool(a,false)||is_bool(b,false))return boolean(false);
        if(a==b)return a;}
    if(op=="or"){if(is_bool(a,false))return b;if(is_bool(b,false))return a;
        if(is_bool(a,true)||is_bool(b,true))return boolean(true);
        if(a==b)return a;}
    if(op=="imp"){if(is_bool(a,false)||is_bool(b,true)||a==b)return boolean(true);if(is_bool(a,true))return b;}
    if(op=="bitand"||op=="bitor"||op=="xor"){
        if(is_number(b,"0"))return op=="bitand"?number(Integer(0),e.type):a;
        if(is_number(a,"0"))return op=="bitand"?number(Integer(0),e.type):b;
        if(a==b)return op=="xor"?number(Integer(0),e.type):a;
    }
    if((op=="shl"||op=="shr")&&is_number(b,"0"))return a;
    return {};
}
// Freshen all local binders while replacing free parameters simultaneously.
// Names are allocated from a globally fresh set, including every variable and
// binder in replacements, so no capture is possible even under shadowing.
class Substitution {
    Budget& budget_;
    std::set<std::string> names_;
    std::size_t next_{};
    CopyBudget copies_;
    using Bindings=std::map<std::string,const Expr*>;
    using Renames=std::map<std::string,std::string>;
    void gather(const Expr& e,std::size_t d){
        budget_.tick();budget_.depth(d);
        names_.insert(e.text);
        for(auto& n:e.names){budget_.tick();names_.insert(n);}
        for(auto& k:e.kids)gather(k,d+1);
    }
    std::string fresh(){
        while(true){budget_.tick();auto n="_pgv"+std::to_string(next_++);
            if(names_.insert(n).second){copies_.name(n);return n;}}
    }
    void count(const Expr& e,std::size_t d){
        copies_.tree(e,d);
    }
    Expr walk(const Expr& e,const Bindings& bindings,const Renames& renames,std::size_t d){
        budget_.tick();budget_.depth(d);
        if(e.op==Op::Var){
            auto r=renames.find(e.text);
            if(r!=renames.end()){count(e,d);copies_.name(r->second);return variable(r->second,e.type);}
            auto i=bindings.find(e.text);
            if(i!=bindings.end()){count(*i->second,d);return *i->second;}
        }
        copies_.header(e,d);
        Expr o{e.op,e.type,e.text,{},e.names};
        if(e.op==Op::Let){
            o.kids.push_back(walk(e.kids[0],bindings,renames,d+1));
            auto nested=renames;o.text=fresh();nested[e.text]=o.text;
            o.kids.push_back(walk(e.kids[1],bindings,nested,d+1));
        }else if(e.op==Op::Lambda||e.op==Op::Branch){
            auto nested=renames;
            for(std::size_t i=0;i<e.names.size();++i){o.names[i]=fresh();nested[e.names[i]]=o.names[i];}
            for(const auto& k:e.kids)o.kids.push_back(walk(k,bindings,nested,d+1));
        }else for(auto& k:e.kids)o.kids.push_back(walk(k,bindings,renames,d+1));
        return o;
    }
public:
    explicit Substitution(Budget& budget):budget_(budget),copies_(budget){}
    Expr run(const Expr& e,const std::vector<std::string>& names,const std::vector<const Expr*>& args){
        require(names.size()==args.size(),"substitution arity mismatch");
        gather(e,0);Bindings bindings;
        for(std::size_t i=0;i<args.size();++i){gather(*args[i],0);bindings[names[i]]=args[i];names_.insert(names[i]);}
        return walk(e,bindings,{},0);
    }
};
// The certificate grammar proves only these local equivalences. The checker
// independently derives the exact replacement from the old typed subtree.
inline std::optional<Expr> derive(const Program& p,const Expr& e,RewriteRule rule,Budget& b,std::size_t max_unfold){
    b.tick();
    switch(rule){
    case RewriteRule::Constant:return constant(e,b);
    case RewriteRule::Identity:return identity(e);
    case RewriteRule::Projection:
        if((e.op==Op::First||e.op==Op::Second)&&e.kids[0].op==Op::Pair)
            return e.kids[0].kids[e.op==Op::First?0:1];
        return {};
    case RewriteRule::PairEta:
        if(e.op==Op::Pair&&e.kids[0].op==Op::First&&e.kids[1].op==Op::Second&&
           e.kids[0].kids[0]==e.kids[1].kids[0])return e.kids[0].kids[0];
        return {};
    case RewriteRule::Conditional:
        if(e.op==Op::If&&e.kids[0].op==Op::Bool)return e.kids[is_bool(e.kids[0],true)?1:2];
        return {};
    case RewriteRule::EqualBranches:
        if(e.op==Op::If&&e.kids[1]==e.kids[2])return e.kids[1];
        return {};
    case RewriteRule::BooleanConditional:
        if(e.op==Op::If&&is_bool(e.kids[1],true)&&is_bool(e.kids[2],false))return e.kids[0];
        return {};
    case RewriteRule::Let:
        if(e.op==Op::Let)return Substitution(b).run(e.kids[1],{e.text},{&e.kids[0]});
        return {};
    case RewriteRule::Beta:
        if(e.op==Op::Apply&&e.kids[0].op==Op::Lambda){
            std::vector<const Expr*> args;
            for(std::size_t i=1;i<e.kids.size();++i)args.push_back(&e.kids[i]);
            return Substitution(b).run(e.kids[0].kids[0],e.kids[0].names,args);
        }
        return {};
    case RewriteRule::Match:case RewriteRule::Fold:{
        if(e.op!=(rule==RewriteRule::Match?Op::Match:Op::Fold)||e.kids[0].op!=Op::Construct)return {};
        const auto& ctor=e.kids[0];
        for(std::size_t i=1;i<e.kids.size();++i){
            auto& branch=e.kids[i];if(branch.text!=ctor.text)continue;
            CopyBudget copies(b);
            std::vector<Expr> recursive_args;
            std::vector<const Expr*> args;
            for(auto& field:ctor.kids)args.push_back(&field);
            if(rule==RewriteRule::Fold)for(auto& field:ctor.kids)if(field.type==ctor.type){
                copies.tree(e);copies.tree(field);
                Expr recursive=e;recursive.kids[0]=field;recursive_args.push_back(std::move(recursive));
            }
            for(auto& arg:recursive_args)args.push_back(&arg);
            return Substitution(b).run(branch.kids[0],branch.names,args);
        }return {};
    }
    case RewriteRule::NatZero:
        if(e.op==Op::NatRec&&is_number(e.kids[0],"0"))return e.kids[1];
        return {};
    case RewriteRule::NatSuccessor:
        if(e.op==Op::NatRec&&e.kids[0].op==Op::Number){
            auto n=literal(e.kids[0].text,nat_type(),b.limits());
            if(n==Integer(0)||n>Integer(std::to_string(max_unfold)))return {};
            CopyBudget copies(b);copies.tree(e);copies.tree(e.kids[2]);copies.tree(e.kids[0]);
            Expr predecessor=number(n-Integer(1));Expr rec=e;rec.kids[0]=predecessor;
            return Expr{Op::Apply,e.type,"",{e.kids[2],predecessor,std::move(rec)}};
        }return {};
    case RewriteRule::Inline:
        if(e.op==Op::Call){
            const auto& f=function(p,e.text);std::vector<std::string> names;
            std::vector<const Expr*> args;
            for(const auto& a:f.params)names.push_back(a.name);
            for(const auto& arg:e.kids)args.push_back(&arg);
            return Substitution(b).run(f.body,names,args);
        }return {};
    }
    return {};
}
}
}
