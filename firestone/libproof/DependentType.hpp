#pragma once
#include "Universe.hpp"

namespace Firestone::proof::dtt {
enum class Kind { Universe, Var, Pi, Lambda, Apply, Let, Sigma, Pair, First, Second, Nat, Zero, Succ, NatRec, Id, Refl, J, Family, Construct, Eliminate };
class Expr {
    struct Node;
    std::shared_ptr<const Node> node_;
    explicit Expr(std::shared_ptr<const Node> node):node_(std::move(node)){}
public:
    Expr()=delete;
    Expr(const Expr&)=default;
    Expr& operator=(const Expr&)=default;
    static Expr make(Kind kind,std::vector<Expr> args={},std::size_t index=0);
    Kind kind()const;
    std::size_t index()const;
    const std::vector<Expr>& args()const;
    const std::string& key()const;
    std::size_t depth()const;
    friend bool operator==(const Expr& a,const Expr& b){return a.key()==b.key();}
    friend bool operator!=(const Expr& a,const Expr& b){return !(a==b);}
};
struct Expr::Node {Kind kind;std::size_t index;std::vector<Expr> args;std::string key;std::size_t depth;};
inline Kind Expr::kind()const{return node_->kind;}
inline std::size_t Expr::index()const{return node_->index;}
inline const std::vector<Expr>& Expr::args()const{return node_->args;}
inline const std::string& Expr::key()const{return node_->key;}
inline std::size_t Expr::depth()const{return node_->depth;}
inline Expr Expr::make(Kind kind,std::vector<Expr> args,std::size_t index){
    std::size_t arity=0;
    switch(kind){
    case Kind::Universe:bounded(index<=max_universe,"universe level limit");break;
    case Kind::Var:bounded(index<=structural_depth,"DTT variable limit");break;
    case Kind::Nat:case Kind::Zero:break;
    case Kind::First:case Kind::Second:case Kind::Succ:arity=1;break;
    case Kind::Pi:case Kind::Lambda:case Kind::Apply:case Kind::Sigma:case Kind::Refl:arity=2;break;
    case Kind::Let:case Kind::Pair:case Kind::Id:arity=3;break;
    case Kind::NatRec:arity=4;break;
    case Kind::J:arity=6;break;
    // Extension tags are syntax only. FSD1 rejects them; Henpeck validates
    // their arities and typing against an independently admitted signature.
    case Kind::Family:case Kind::Construct:case Kind::Eliminate:
        bounded(args.size()<=64&&index<=65535,"inductive term limit");arity=args.size();break;
    default:throw Error("unknown dependent term");
    }
    require(args.size()==arity,"DTT term arity");
    require(index==0||kind==Kind::Universe||kind==Kind::Var||kind==Kind::Family||kind==Kind::Construct||kind==Kind::Eliminate,"unexpected DTT index");
    std::string key=std::to_string(static_cast<unsigned>(kind))+";"+std::to_string(index)+";";
    std::size_t depth=1;
    for(const auto& a:args){depth=std::max(depth,a.depth()+1);bounded(key.size()+a.key().size()<=structural_limit,"DTT term size limit");field(key,a.key());}
    bounded(depth<=structural_depth&&key.size()<=structural_limit,"DTT structural limit");
    return Expr(std::make_shared<Node>(Node{kind,index,std::move(args),std::move(key),depth}));
}
inline Expr universe(Level level){return Expr::make(Kind::Universe,{},level);}
inline Expr var(std::size_t i){return Expr::make(Kind::Var,{},i);}
inline Expr pi(Expr a,Expr b){return Expr::make(Kind::Pi,{a,b});}
inline Expr lam(Expr a,Expr b){return Expr::make(Kind::Lambda,{a,b});}
inline Expr app(Expr f,Expr a){return Expr::make(Kind::Apply,{f,a});}
inline Expr sigma(Expr a,Expr b){return Expr::make(Kind::Sigma,{a,b});}
inline Expr nat(){return Expr::make(Kind::Nat);}
inline Expr zero(){return Expr::make(Kind::Zero);}
inline Expr succ(Expr n){return Expr::make(Kind::Succ,{n});}
inline Expr id(Expr a,Expr x,Expr y){return Expr::make(Kind::Id,{a,x,y});}
inline Expr refl(Expr a,Expr x){return Expr::make(Kind::Refl,{a,x});}
inline bool binds(Kind k,std::size_t child){
    return ((k==Kind::Pi||k==Kind::Lambda||k==Kind::Sigma)&&child==1)||(k==Kind::Let&&child==2);
}
inline Expr lift(const Expr& t,std::ptrdiff_t amount,std::size_t cutoff,Budget& budget){
    budget.tick();
    if(t.kind()==Kind::Var&&t.index()>=cutoff){
        bounded(amount>=-static_cast<std::ptrdiff_t>(structural_depth)&&amount<=static_cast<std::ptrdiff_t>(structural_depth),"DTT shift limit");
        auto n=static_cast<std::ptrdiff_t>(t.index())+amount;
        require(n>=0&&static_cast<std::size_t>(n)>=cutoff,"DTT variable escapes");
        return var(static_cast<std::size_t>(n));
    }
    std::vector<Expr> a;
    for(std::size_t i=0;i<t.args().size();++i)a.push_back(lift(t.args()[i],amount,cutoff+(binds(t.kind(),i)?1:0),budget));
    return Expr::make(t.kind(),std::move(a),t.index());
}
inline Expr subst(const Expr& t,const Expr& value,std::size_t index,Budget& budget){
    budget.tick();
    if(t.kind()==Kind::Var){
        if(t.index()==index)return lift(value,static_cast<std::ptrdiff_t>(index),0,budget);
        if(t.index()>index)return var(t.index()-1);
        return t;
    }
    std::vector<Expr> a;
    for(std::size_t i=0;i<t.args().size();++i)a.push_back(subst(t.args()[i],value,index+(binds(t.kind(),i)?1:0),budget));
    return Expr::make(t.kind(),std::move(a),t.index());
}
// No general recursion, fixpoint, axioms, impredicativity, Type:Type, proof
// irrelevance, or conversion callbacks. Normalize beta, let, projections,
// natural-number iota, and based identity elimination.
inline Expr normalize(const Expr& t,Budget& budget,std::size_t depth=1){
    budget.tick();budget.depth(depth);
    const auto rec=[&](const Expr& e){return normalize(e,budget,depth+1);};
    std::vector<Expr> a;
    for(const auto& child:t.args())a.push_back(rec(child));
    switch(t.kind()){
    case Kind::Apply:
        if(a[0].kind()==Kind::Lambda)return rec(subst(a[0].args()[1],a[1],0,budget));
        break;
    case Kind::Let:return rec(subst(a[2],a[1],0,budget));
    case Kind::First:case Kind::Second:
        if(a[0].kind()==Kind::Pair)return a[0].args()[t.kind()==Kind::First?1:2];
        break;
    case Kind::NatRec:
        if(a[3].kind()==Kind::Zero)return a[1];
        if(a[3].kind()==Kind::Succ){
            auto predecessor=a[3].args()[0];
            auto induction=Expr::make(Kind::NatRec,{a[0],a[1],a[2],predecessor});
            return rec(app(app(a[2],predecessor),induction));
        }
        break;
    case Kind::J:
        if(a[5].kind()==Kind::Refl)return a[3];
        break;
    default:break;
    }
    return Expr::make(t.kind(),std::move(a),t.index());
}
}
