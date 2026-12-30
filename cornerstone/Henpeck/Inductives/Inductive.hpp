#pragma once
#include <libproof/DTT.hpp>

namespace Henpeck::inductive {
namespace dt = Firestone::proof::dtt;
using Firestone::proof::Budget;
using Firestone::proof::Limits;
using Firestone::proof::Status;
using Firestone::proof::Diagnostic;
using Firestone::proof::Error;
using Firestone::proof::require;
using Firestone::proof::bounded;
using Firestone::proof::field;
using dt::Expr;
using dt::Kind;
using dt::app;
using dt::pi;
using dt::var;
using dt::nat;
using dt::universe;

// A level-zero strictly positive signature. Positive fields may contain
// arbitrary nesting of products and function codomains. Function domains
// are Nat-dependent FSD1 types; recursive occurrences there are never admitted.
// Family indices are Nat, including previously bound Nat product/arrow slots.
struct Field {
    std::optional<Expr> ordinary;
    std::size_t recursive_family = 0;
    std::vector<Expr> indices;
    std::optional<Expr> nested{};
    static Field data(Expr type) { return {std::move(type),0,{},{}}; }
    static Field recursive(std::size_t family,std::vector<Expr> indices={}) {
        return {{},family,std::move(indices),{}};
    }
    static Field positive(Expr type) { return {{},0,{},std::move(type)}; }
};
struct Family { std::string name; std::size_t index_count=0; };
struct Constructor {
    std::string name;
    std::size_t family;
    std::vector<Field> fields;
    std::vector<Expr> result_indices;
};
inline Expr family(std::size_t id,std::vector<Expr> indices={}) {
    return Expr::make(Kind::Family,std::move(indices),id);
}
inline Expr construct(std::size_t id,std::vector<Expr> args={}) {
    return Expr::make(Kind::Construct,std::move(args),id);
}
inline Expr eliminate(std::size_t id,const std::vector<Expr>& motives,
                      const std::vector<Expr>& methods,Expr x) {
    std::vector<Expr> args=motives;
    args.insert(args.end(),methods.begin(),methods.end());
    args.push_back(std::move(x));
    return Expr::make(Kind::Eliminate,std::move(args),id);
}

inline Expr decode(std::string_view input,Budget& b,std::size_t depth);

class Signature {
    std::vector<Family> families_;
    std::vector<Constructor> constructors_;
    std::string key_;
    Signature(std::vector<Family> families,std::vector<Constructor> constructors)
      :families_(std::move(families)),constructors_(std::move(constructors)){}
    static void index(const Expr& expr,const std::vector<Field>& prior,Budget& b) {
        b.tick(); b.depth(expr.depth());
        if(expr.kind()==Kind::Zero)return;
        if(expr.kind()==Kind::Succ){ index(expr.args()[0],prior,b);return; }
        require(expr.kind()==Kind::Var&&expr.index()<prior.size(),"index must be Nat literal/successor/prior Nat field");
        const auto& f=prior[prior.size()-expr.index()-1];
        require(f.ordinary&&*f.ordinary==nat(),"index refers to non-Nat field");
    }
    void indices(std::size_t fid,const std::vector<Expr>& xs,const std::vector<Field>& prior,Budget& b)const{
        require(fid<families_.size(),"unknown inductive family");
        require(xs.size()==families_[fid].index_count,"inductive index arity mismatch");
        for(const auto& x:xs)index(x,prior,b);
    }
    static void only_nat_context(const Expr& t,const std::vector<Field>& prior,Budget& b,std::size_t cutoff=0){
        b.tick();b.depth(t.depth());
        if(t.kind()==Kind::Var&&t.index()>=cutoff){
            auto i=t.index()-cutoff;require(i<prior.size(),"open positive field type");
            const auto& f=prior[prior.size()-i-1];
            require(f.ordinary&&*f.ordinary==nat(),"dependent field refers to non-Nat slot");
        }
        for(std::size_t i=0;i<t.args().size();++i)only_nat_context(t.args()[i],prior,b,cutoff+(dt::binds(t.kind(),i)?1:0));
    }
    static void ordinary_positive(const Expr& t,const std::vector<Field>& prior,Budget& b){
        only_nat_context(t,prior,b);
        // Only Nat slots can occur free. Close the whole telescope with Nat
        // placeholders for unused non-Nat slots. FSD1 rejects family tags,
        // so no negative recursive references can hide behind a definition.
        auto term=t,expected=universe(0);
        for(std::size_t i=0;i<prior.size();++i){term=dt::lam(nat(),term);expected=pi(nat(),expected);}
        auto checked=dt::Checker().check_with_budget(term,expected,b);
        if(!checked)throw Error("positive ordinary component is not an FSD1 Nat-dependent Type0",checked.diagnostic.status);
    }
    void positive(const Expr& t,const std::vector<Field>& prior,Budget& b,std::size_t depth=0)const {
        b.tick();b.depth(depth);bounded(depth<=128,"positive field depth");
        if(t.kind()==Kind::Family){indices(t.index(),t.args(),prior,b);return;}
        if(t.kind()==Kind::Sigma||t.kind()==Kind::Pi){
            const auto& a=t.args();
            if(t.kind()==Kind::Pi){
                ordinary_positive(a[0],prior,b);
            }else positive(a[0],prior,b,depth+1);
            auto more=prior;more.push_back(Field::data(a[0]));
            positive(a[1],more,b,depth+1);return;
        }
        ordinary_positive(t,prior,b);
    }

public:
    const std::vector<Family>& families()const noexcept{return families_;}
    const std::vector<Constructor>& constructors()const noexcept{return constructors_;}
    const std::string& key()const noexcept{return key_;}
    static Signature admit(const std::vector<Family>& fs,const std::vector<Constructor>& cs,Budget& b) {
        bounded(!fs.empty()&&fs.size()<=16&&cs.size()<=32,"inductive signature size");
        Signature s(fs,cs);
        std::set<std::string> names;
        std::string out="HIS1;"+std::to_string(fs.size())+";";
        for(const auto& f:fs){
            b.tick(); Firestone::proof::check_name(f.name);
            require(names.insert(f.name).second,"duplicate family name");
            bounded(f.index_count<=8,"inductive index count");
            field(out,f.name);out+=std::to_string(f.index_count)+";";
        }
        out+=std::to_string(cs.size())+";";
        for(const auto& c:cs){
            b.tick(); Firestone::proof::check_name(c.name);
            require(names.insert(c.name).second,"duplicate constructor name");
            bounded(c.fields.size()<=16,"constructor field count");
            field(out,c.name);out+=std::to_string(c.family)+";"+std::to_string(c.fields.size())+";";
            std::vector<Field> prior;
            for(const auto& f:c.fields){
                b.tick();
                if(f.ordinary){
                    require(f.indices.empty()&&f.recursive_family==0&&!f.nested,"ordinary field contains recursive metadata");
                    // Infer the type by checking it inhabits Type0, using the
                    // original closed FSD1 checker. No family tags can enter.
                    auto checked=dt::Checker().check_with_budget(*f.ordinary,universe(0),b);
                    if(!checked)throw Error(checked.diagnostic.message,checked.diagnostic.status);
                    out+="0;";field(out,f.ordinary->key());
                }else if(f.nested){
                    require(f.indices.empty()&&f.recursive_family==0,"positive field contains direct recursive metadata");
                    s.positive(*f.nested,prior,b);
                    out+="2;";field(out,f.nested->key());
                }else{
                    s.indices(f.recursive_family,f.indices,prior,b);
                    out+="1;"+std::to_string(f.recursive_family)+";"+std::to_string(f.indices.size())+";";
                    for(const auto& i:f.indices)field(out,i.key());
                }
                prior.push_back(f);
                bounded(out.size()<=b.limits().bytes,"signature byte limit");
            }
            s.indices(c.family,c.result_indices,prior,b);
            out+=std::to_string(c.result_indices.size())+";";
            for(const auto& i:c.result_indices)field(out,i.key());
            bounded(out.size()<=b.limits().bytes,"signature byte limit");
        }
        bounded(out.size()<=b.limits().bytes,"signature byte limit");
        s.key_=std::move(out);return s;
    }
    static Signature admit(const std::vector<Family>& fs,const std::vector<Constructor>& cs,Limits limits={}) {
        Budget b(limits);return admit(fs,cs,b);
    }
    static Signature decode(std::string_view input,Budget& b){
        using Firestone::proof::wire::Reader;
        bounded(input.size()<=b.limits().bytes,"signature byte limit");
        require(input.substr(0,5)=="HIS1;","inductive signature magic");
        Reader r(input.substr(5),b);
        auto nf=r.number(';'); bounded(nf>0&&nf<=16,"family count");
        std::vector<Family> fs; std::vector<Constructor> cs;
        for(std::size_t i=0;i<nf;++i)fs.push_back({std::string(r.take()),r.number(';')});
        auto nc=r.number(';');bounded(nc<=32,"constructor count");
        for(std::size_t i=0;i<nc;++i){
            Constructor c{std::string(r.take()),r.number(';'),{},{}};
            auto n=r.number(';');bounded(n<=16,"constructor field count");
            for(std::size_t j=0;j<n;++j){
                auto tag=r.number(';');
                if(tag==0)c.fields.push_back(Field::data(dt::decode(r.take(),b)));
                else if(tag==2)c.fields.push_back(Field::positive(inductive::decode(r.take(),b,1)));
                else{
                    require(tag==1,"inductive field tag");
                    auto fid=r.number(';'),ni=r.number(';');bounded(ni<=8,"recursive index count");
                    std::vector<Expr> xs;
                    for(std::size_t k=0;k<ni;++k)xs.push_back(dt::decode(r.take(),b));
                    c.fields.push_back(Field::recursive(fid,std::move(xs)));
                }
            }
            auto ni=r.number(';');bounded(ni<=8,"result index count");
            for(std::size_t k=0;k<ni;++k)c.result_indices.push_back(dt::decode(r.take(),b));
            cs.push_back(std::move(c));
        }
        r.end();auto s=admit(fs,cs,b);require(s.key()==input,"noncanonical inductive signature");return s;
    }
};

inline Expr substitute_index(const Expr& expr,const std::vector<Expr>& prior,Budget& b){
    b.tick();
    if(expr.kind()==Kind::Zero)return expr;
    if(expr.kind()==Kind::Succ)return dt::succ(substitute_index(expr.args()[0],prior,b));
    require(expr.kind()==Kind::Var&&expr.index()<prior.size(),"invalid index substitution");
    return prior[prior.size()-expr.index()-1];
}
inline std::vector<Expr> substitute_indices(const std::vector<Expr>& xs,const std::vector<Expr>& prior,Budget& b){
    std::vector<Expr> result;
    for(const auto& x:xs)result.push_back(substitute_index(x,prior,b));
    return result;
}
inline Expr apply_all(Expr f,const std::vector<Expr>& xs){
    for(const auto& x:xs)f=app(f,x);
    return f;
}

// The grammar is preserved by instantiating only Nat family indices. Closed
// ordinary leaves do not depend on the enclosing constructor telescope.
inline Expr field_shape(const Field& f){
    if(f.ordinary)return *f.ordinary;
    if(f.nested)return *f.nested;
    return family(f.recursive_family,f.indices);
}
inline std::vector<Expr> lift_all(const std::vector<Expr>& xs,Budget& b){
    std::vector<Expr> out;for(const auto& x:xs)out.push_back(dt::lift(x,1,0,b));return out;
}
// Simultaneous capture-avoiding substitution of the enclosing telescope.
// This also instantiates ordinary dependent function domains (e.g. R(m,n)).
inline Expr instantiate_positive(const Expr& shape,const std::vector<Expr>& prior,Budget& b,std::size_t cutoff=0){
    b.tick();b.depth(shape.depth());
    if(shape.kind()==Kind::Var&&shape.index()>=cutoff){
        auto i=shape.index()-cutoff;require(i<prior.size(),"open positive field substitution");
        return dt::lift(prior[prior.size()-i-1],static_cast<std::ptrdiff_t>(cutoff),0,b);
    }
    std::vector<Expr> args;
    for(std::size_t i=0;i<shape.args().size();++i)args.push_back(instantiate_positive(shape.args()[i],prior,b,cutoff+(dt::binds(shape.kind(),i)?1:0)));
    return Expr::make(shape.kind(),std::move(args),shape.index());
}
inline Expr field_type(const Field& f,const std::vector<Expr>& prior,Budget& b){
    return f.ordinary?*f.ordinary:instantiate_positive(field_shape(f),prior,b);
}
inline std::size_t positive_leaves(const Expr& shape){
    if(shape.kind()==Kind::Family)return 1;
    if(shape.kind()==Kind::Sigma)return positive_leaves(shape.args()[0])+positive_leaves(shape.args()[1]);
    if(shape.kind()==Kind::Pi)return positive_leaves(shape.args()[1]);
    return 0;
}
inline std::size_t hypotheses(const Field& f){return f.ordinary?0:positive_leaves(field_shape(f));}
// Generate induction hypotheses (or their computation) in left-to-right leaf
// order. A positive function contributes a function of its argument, never a
// recursive call on the function itself. Sigma's second component is evaluated
// in a telescope containing the actual first projection.
inline std::vector<Expr> positive_hypotheses(const Expr& shape,const Expr& subject,
        const std::vector<Expr>& prior,const std::vector<Expr>& context,bool types,Budget& b){
    b.tick();b.depth(shape.depth());
    if(shape.kind()==Kind::Family){
        if(types)return {app(apply_all(context.at(shape.index()),substitute_indices(shape.args(),prior,b)),subject)};
        auto args=context;args.back()=subject;
        return {Expr::make(Kind::Eliminate,std::move(args),shape.index())};
    }
    if(shape.kind()==Kind::Sigma){
        auto first=Expr::make(Kind::First,{subject});
        auto result=positive_hypotheses(shape.args()[0],first,prior,context,types,b);
        auto more=prior;more.push_back(first);
        auto tail=positive_hypotheses(shape.args()[1],Expr::make(Kind::Second,{subject}),more,context,types,b);
        result.insert(result.end(),tail.begin(),tail.end());return result;
    }
    if(shape.kind()==Kind::Pi){
        auto more=lift_all(prior,b);more.push_back(var(0));
        auto result=positive_hypotheses(shape.args()[1],app(dt::lift(subject,1,0,b),var(0)),more,lift_all(context,b),types,b);
        for(auto& x:result)x=Expr::make(types?Kind::Pi:Kind::Lambda,{instantiate_positive(shape.args()[0],prior,b),x});
        return result;
    }
    return {};
}

namespace detail {
// The method telescope used by both the eliminator rule and named elaboration.
// Motives live in the surrounding context; each is lifted over the preceding
// constructor fields and induction hypotheses before it is applied.
inline Expr branch_type(const Signature& s,std::size_t cid,const std::vector<Expr>& motives,Budget& b){
    const auto& c=s.constructors()[cid];
    const auto n=c.fields.size();
    std::vector<Expr> field_types,ih_types;
    for(const auto& f:c.fields)field_types.push_back(field_shape(f));
    for(std::size_t i=0;i<n;++i){
        const auto& f=c.fields[i];if(f.ordinary)continue;
        const auto depth=n+ih_types.size();
        std::vector<Expr> prior,context;
        for(std::size_t j=0;j<i;++j)prior.push_back(var(depth-j-1));
        for(const auto& m:motives)context.push_back(dt::lift(m,static_cast<std::ptrdiff_t>(depth),0,b));
        auto ih=positive_hypotheses(field_shape(f),var(depth-i-1),prior,context,true,b);
        for(std::size_t j=0;j<ih.size();++j)ih_types.push_back(dt::lift(ih[j],static_cast<std::ptrdiff_t>(j),0,b));
    }
    const auto depth=n+ih_types.size();
    std::vector<Expr> args;
    for(std::size_t j=0;j<n;++j)args.push_back(var(depth-j-1));
    auto is=substitute_indices(c.result_indices,args,b);
    auto P=dt::lift(motives[c.family],static_cast<std::ptrdiff_t>(depth),0,b);
    auto result=app(apply_all(std::move(P),is),construct(cid,args));
    for(auto i=ih_types.rbegin();i!=ih_types.rend();++i)result=pi(*i,result);
    for(auto i=field_types.rbegin();i!=field_types.rend();++i)result=pi(*i,result);
    return result;
}
}

// Conversion for the separate inductive foundation. Reduces each recursive
// elimination exclusively on immediate constructor children. The checker
// validates typing and exact signature before conversion.
inline Expr normalize(const Signature& s,const Expr& t,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    const auto rec=[&](const Expr& e){return normalize(s,e,b,depth+1);};
    std::vector<Expr> a;
    for(const auto& x:t.args())a.push_back(rec(x));
    switch(t.kind()){
    case Kind::Apply:
        if(a[0].kind()==Kind::Lambda)return rec(dt::subst(a[0].args()[1],a[1],0,b));
        break;
    case Kind::Let:return rec(dt::subst(a[2],a[1],0,b));
    case Kind::First:case Kind::Second:
        if(a[0].kind()==Kind::Pair)return a[0].args()[t.kind()==Kind::First?1:2];
        break;
    case Kind::NatRec:
        if(a[3].kind()==Kind::Zero)return a[1];
        if(a[3].kind()==Kind::Succ){
            auto p=a[3].args()[0];
            return rec(app(app(a[2],p),Expr::make(Kind::NatRec,{a[0],a[1],a[2],p})));
        }
        break;
    case Kind::J:
        if(a[5].kind()==Kind::Refl)return a[3];
        break;
    case Kind::Eliminate:{
        const auto nf=s.families().size(),nc=s.constructors().size();
        require(t.index()<nf&&a.size()==nf+nc+1,"invalid elimination shape");
        const auto& x=a.back();
        if(x.kind()!=Kind::Construct)break;
        require(x.index()<nc,"unknown constructor");
        const auto& c=s.constructors()[x.index()];
        require(c.family==t.index()&&x.args().size()==c.fields.size(),"wrong elimination target");
        auto result=apply_all(a[nf+x.index()],x.args());
        for(std::size_t i=0;i<c.fields.size();++i)if(!c.fields[i].ordinary){
            std::vector<Expr> prior(x.args().begin(),x.args().begin()+static_cast<std::ptrdiff_t>(i));
            for(const auto& ih:positive_hypotheses(field_shape(c.fields[i]),x.args()[i],prior,a,false,b))result=app(result,ih);
        }
        return rec(result);
    }
    default:break;
    }
    return Expr::make(t.kind(),std::move(a),t.index());
}

class Checker;
class CheckedTerm {
    friend class Checker;
    Expr term_,type_;
    Signature signature_;
    CheckedTerm(Expr t,Expr type,Signature s):term_(std::move(t)),type_(std::move(type)),signature_(std::move(s)){}
public:
    CheckedTerm(const CheckedTerm&)=default;
    CheckedTerm& operator=(const CheckedTerm&)=default;
    const Expr& term()const noexcept{return term_;}
    const Expr& type()const noexcept{return type_;}
    const Signature& signature()const noexcept{return signature_;}
};
struct Result {
    std::optional<CheckedTerm> checked;
    Diagnostic diagnostic;
    explicit operator bool()const{return checked.has_value();}
};
class Checker {
    Signature signature_;
    using Env=std::vector<Expr>;
    Expr norm(const Expr& a,Budget& b)const{return normalize(signature_,a,b);}
    bool conversion(const Expr& a,const Expr& b,Budget& budget)const{return norm(a,budget)==norm(b,budget);}
    void same(const Expr& a,const Expr& b,Budget& budget)const{require(conversion(a,b,budget),"dependent type mismatch");}
    dt::Level sort(const Expr& t,Env& env,Budget& budget,std::size_t depth)const{
        auto type=norm(infer(t,env,budget,depth+1),budget);
        require(type.kind()==Kind::Universe,"dependent type must inhabit universe");return type.index();
    }
    Expr under(const Expr& a,const Expr& body,Env& env,Budget& budget,std::size_t depth)const{
        env.push_back(a);auto out=infer(body,env,budget,depth+1);env.pop_back();return out;
    }
    Expr motive_type(std::size_t fid,dt::Level level)const{
        auto n=signature_.families()[fid].index_count;
        std::vector<Expr> xs;
        for(std::size_t i=0;i<n;++i)xs.push_back(var(n-i-1));
        Expr result=pi(family(fid,xs),universe(level));
        for(std::size_t i=0;i<n;++i)result=pi(nat(),result);
        return result;
    }
    Expr infer(const Expr& t,Env& env,Budget& budget,std::size_t depth)const{
        budget.tick();budget.depth(depth);
        const auto& a=t.args();
        const auto sub=[&](const Expr& x){return infer(x,env,budget,depth+1);};
        const auto check=[&](const Expr& x,const Expr& type){same(sub(x),type,budget);};
        const auto at=[&](const Expr& x){return lift(x,1,0,budget);};
        switch(t.kind()){
        case Kind::Universe:return universe(dt::successor(t.index()));
        case Kind::Var:
            require(t.index()<env.size(),"unbound dependent variable");
            return lift(env[env.size()-1-t.index()],static_cast<std::ptrdiff_t>(t.index()+1),0,budget);
        case Kind::Pi:case Kind::Sigma:{
            auto u=sort(a[0],env,budget,depth);env.push_back(a[0]);
            auto v=sort(a[1],env,budget,depth);env.pop_back();return universe(dt::product_universe(u,v));
        }
        case Kind::Lambda:{
            sort(a[0],env,budget,depth);return pi(a[0],under(a[0],a[1],env,budget,depth));
        }
        case Kind::Apply:{
            auto f=norm(sub(a[0]),budget);require(f.kind()==Kind::Pi,"dependent application requires Pi");
            check(a[1],f.args()[0]);return subst(f.args()[1],a[1],0,budget);
        }
        case Kind::Let:{
            sort(a[0],env,budget,depth);check(a[1],a[0]);auto type=under(a[0],a[2],env,budget,depth);
            return subst(type,a[1],0,budget);
        }
        case Kind::Pair:{
            sort(a[0],env,budget,depth);auto s=norm(a[0],budget);require(s.kind()==Kind::Sigma,"pair annotation must be Sigma");
            check(a[1],s.args()[0]);check(a[2],subst(s.args()[1],a[1],0,budget));return a[0];
        }
        case Kind::First:case Kind::Second:{
            auto s=norm(sub(a[0]),budget);require(s.kind()==Kind::Sigma,"projection requires Sigma");
            return t.kind()==Kind::First?s.args()[0]:subst(s.args()[1],Expr::make(Kind::First,{a[0]}),0,budget);
        }
        case Kind::Nat:return universe(0);
        case Kind::Zero:return nat();
        case Kind::Succ:check(a[0],nat());return nat();
        case Kind::NatRec:{
            // rec P z s n : P n, P : Pi Nat Type_u.
            auto motive=norm(sub(a[0]),budget);
            require(motive.kind()==Kind::Pi,"NatRec motive must be Pi");
            same(motive.args()[0],nat(),budget);
            require(norm(motive.args()[1],budget).kind()==Kind::Universe,"NatRec motive must return types");
            check(a[1],app(a[0],dt::zero()));check(a[3],nat());
            auto ih=app(at(a[0]),var(0));
            auto result=app(lift(a[0],2,0,budget),succ(var(1)));
            check(a[2],pi(nat(),pi(ih,result)));
            return app(a[0],a[3]);
        }
        case Kind::Id:{
            auto u=sort(a[0],env,budget,depth);check(a[1],a[0]);check(a[2],a[0]);return universe(u);
        }
        case Kind::Refl:{
            sort(a[0],env,budget,depth);check(a[1],a[0]);return id(a[0],a[1],a[1]);
        }
        case Kind::Family: {
            require(t.index()<signature_.families().size(),"unknown family");
            require(a.size()==signature_.families()[t.index()].index_count,"family arity mismatch");
            for(const auto& x:a)check(x,nat());
            return universe(0);
        }
        case Kind::Construct: {
            require(t.index()<signature_.constructors().size(),"unknown constructor");
            const auto& c=signature_.constructors()[t.index()];
            require(a.size()==c.fields.size(),"constructor arity mismatch");
            std::vector<Expr> prior;
            for(std::size_t i=0;i<a.size();++i){
                const auto& f=c.fields[i];
                auto type=field_type(f,prior,budget);
                check(a[i],type);prior.push_back(a[i]);
            }
            return family(c.family,substitute_indices(c.result_indices,prior,budget));
        }
        case Kind::Eliminate: {
            const auto nf=signature_.families().size(),nc=signature_.constructors().size();
            require(t.index()<nf&&a.size()==nf+nc+1,"elimination arity mismatch");
            for(std::size_t i=0;i<nf;++i){
                auto mt=norm(sub(a[i]),budget);
                const Expr* tail=&mt;
                for(std::size_t j=0;j<=signature_.families()[i].index_count;++j){
                    require(tail->kind()==Kind::Pi,"induction motive arity");
                    tail=&tail->args()[1];
                }
                require(tail->kind()==Kind::Universe,"induction motive must return types");
                require(mt==norm(motive_type(i,tail->index()),budget),"dependent type mismatch");
            }
            std::vector<Expr> motives(a.begin(),a.begin()+static_cast<std::ptrdiff_t>(nf));
            for(std::size_t i=0;i<nc;++i)check(a[nf+i],detail::branch_type(signature_,i,motives,budget));
            auto type=norm(sub(a.back()),budget);
            require(type.kind()==Kind::Family&&type.index()==t.index(),"elimination scrutinee family mismatch");
            return app(apply_all(a[t.index()],type.args()),a.back());
        }
        case Kind::J:{
            // Based J A x P base y p; P : Pi y:A. Pi p:Id A x y. Type_u.
            sort(a[0],env,budget,depth);check(a[1],a[0]);check(a[4],a[0]);check(a[5],id(a[0],a[1],a[4]));
            auto motive=norm(sub(a[2]),budget);require(motive.kind()==Kind::Pi,"J motive requires Pi");
            same(motive.args()[0],a[0],budget);
            auto inner=norm(motive.args()[1],budget);require(inner.kind()==Kind::Pi,"J equality motive requires Pi");
            same(inner.args()[0],id(at(a[0]),at(a[1]),var(0)),budget);
            require(norm(inner.args()[1],budget).kind()==Kind::Universe,"J motive must return types");
            check(a[3],app(app(a[2],a[1]),refl(a[0],a[1])));
            return app(app(a[2],a[4]),a[5]);
        }
        }
        throw Error("unknown dependent inference");
    }
public:
    explicit Checker(Signature s):signature_(std::move(s)){}
    Result check_with_budget(const Expr& term,const Expr& expected,Budget& b)const{
        try{
            Env env;sort(expected,env,b,1);auto inferred=infer(term,env,b,1);same(inferred,expected,b);
            return {CheckedTerm(term,expected,signature_),{Status::Checked,"inductive dependent type replay succeeded",{}}};
        }catch(const Error& e){return {{},{e.status(),e.what(),{}}};}
        catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}}};}
        catch(const std::exception& e){return {{},{Status::Error,e.what(),{}}};}
    }
    Result check(const Expr& term,const Expr& expected,Limits limits={})const{
        Budget b(limits);return check_with_budget(term,expected,b);
    }
    Expr infer_closed_with_budget(const Expr& term,Budget& b)const{
        Env env;return infer(term,env,b,1);
    }
    Expr infer_closed(const Expr& term,Limits limits={})const{
        Budget b(limits);return infer_closed_with_budget(term,b);
    }
};
inline Expr decode(std::string_view input,Budget& b,std::size_t depth=1){
    using Firestone::proof::wire::Reader;
    b.tick();b.depth(depth);
    bounded(input.size()<=Firestone::proof::structural_limit,"inductive term size");
    Reader r(input,b);auto k=r.number(';'),i=r.number(';');
    require(k<=static_cast<unsigned>(Kind::Eliminate),"unknown inductive term tag");
    std::vector<Expr> xs;
    while(!r.done()){
        bounded(xs.size()<64,"inductive term arity");
        xs.push_back(decode(r.take(),b,depth+1));
    }
    auto result=Expr::make(static_cast<Kind>(k),std::move(xs),i);
    require(result.key()==input,"noncanonical inductive term");
    return result;
}
inline std::string serialize(const CheckedTerm& t,Limits limits={}){
    std::string out="FHI1;";
    field(out,t.signature().key());field(out,t.term().key());field(out,t.type().key());
    Firestone::proof::wire::check_size(out,limits);return out;
}
namespace detail {
inline Result replay(std::string_view input,const Signature* expected,Budget& b){
    try {
        bounded(input.size()<=b.limits().bytes,"inductive artifact limit");
        require(input.substr(0,5)=="FHI1;","inductive artifact magic");
        Firestone::proof::wire::Reader r(input.substr(5),b);
        const auto signature=r.take();
        require(!expected||signature==expected->key(),"inductive signature identity mismatch");
        auto sig=Signature::decode(signature,b);
        auto term=decode(r.take(),b),type=decode(r.take(),b);
        r.end();return Checker(std::move(sig)).check_with_budget(term,type,b);
    }catch(const Error& e){return {{},{e.status(),e.what(),{}}};}
    catch(const std::bad_alloc&){return {{},{Status::ResourceLimit,"allocation failure",{}}};}
    catch(const std::exception& e){return {{},{Status::Error,e.what(),{}}};}
}
}
inline Result check_serialized_with_budget(std::string_view input,Budget& b){
    return detail::replay(input,nullptr,b);
}
inline Result check_serialized(std::string_view input,Limits limits={}){
    Budget b(limits);return check_serialized_with_budget(input,b);
}
// Consumers with an expected theory signature must pin it explicitly. An
// artifact valid under a different signature is not evidence in this one.
inline Result check_serialized_for_with_budget(const Signature& expected,std::string_view input,Budget& b){
    return detail::replay(input,&expected,b);
}
inline Result check_serialized_for(const Signature& expected,std::string_view input,Limits limits={}){
    Budget b(limits);return check_serialized_for_with_budget(expected,input,b);
}

}
