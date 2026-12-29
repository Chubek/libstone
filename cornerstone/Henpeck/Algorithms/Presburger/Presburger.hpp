#pragma once
#include <libproof/LibProof.hpp>
#include <functional>
#include <limits>

// This arithmetic calculus is independent from the HOL theorem kernel.
// Cooper elimination replays a mathematical equivalence; only the separate
// linear/divisibility adapters return Firestone certificates.
namespace Henpeck::Presburger {
namespace fp = Firestone::proof;
using Int = fp::Integer;
using Variable = std::uint32_t;
using Values = std::map<Variable, Int>;
using fp::Budget;
using fp::Limits;

struct Linear {
    std::map<Variable,Int> coefficients;
    Int constant;
    static Linear value(Int n) { return {{},std::move(n)}; }
    static Linear variable(Variable v) { return {{{v,Int(1)}},Int(0)}; }
    friend bool operator==(const Linear& a,const Linear& b) {
        return a.coefficients==b.coefficients && a.constant==b.constant;
    }
};
inline Int coefficient(const Linear& t,Variable v) {
    auto i=t.coefficients.find(v);return i==t.coefficients.end()?Int(0):i->second;
}
inline Linear normalize(Linear t,Budget& b) {
    fp::bounded(t.coefficients.size()<=b.limits().nodes,"linear support limit");
    fp::checked_integer(t.constant,b);
    for(auto i=t.coefficients.begin();i!=t.coefficients.end();){
        b.tick();fp::checked_integer(i->second,b);
        if(i->second.is_zero())i=t.coefficients.erase(i);else ++i;
    }return t;
}
inline Linear scale(Linear a,const Int& k,Budget& b) {
    a.constant=fp::bounded_product(a.constant,k,b);
    for(auto& c:a.coefficients)c.second=fp::bounded_product(c.second,k,b);
    return normalize(std::move(a),b);
}
inline Linear add(Linear a,const Linear& r,Budget& b) {
    a.constant=fp::checked_integer(a.constant+r.constant,b);
    for(const auto& c:r.coefficients){b.tick();auto& n=a.coefficients[c.first];n=fp::checked_integer(n+c.second,b);}
    return normalize(std::move(a),b);
}
inline Int evaluate(const Linear& t,const Values& vals,Budget& b) {
    Int n=fp::checked_integer(t.constant,b);
    for(const auto& c:t.coefficients){
        b.tick();auto i=vals.find(c.first);
        fp::require(i!=vals.end(),"missing Presburger value");
        fp::checked_integer(i->second,b);
        n=fp::checked_integer(n+fp::bounded_product(c.second,i->second,b),b);
    }return n;
}
inline Int lcm(const Int& a,const Int& b,Budget& budget){
    fp::require(a.sign()>0&&b.sign()>0,"LCM arguments must be positive");
    return fp::bounded_product(a/fp::gcd(a,b,budget),b,budget);
}

enum class Kind { False, True, Le, Divides, Not, And, Or };
class Formula {
    struct Node;
    std::shared_ptr<const Node> node_;
    explicit Formula(std::shared_ptr<const Node> n):node_(std::move(n)){}
public:
    Formula();
    Kind kind()const;
    const Linear& linear()const;
    const Int& divisor()const;
    const std::vector<Formula>& children()const;
    static Formula truth(bool v);
    static Formula le(Linear a,Budget& b);
    static Formula divides(Int d,Linear a,Budget& b);
    static Formula negate(Formula a);
    static Formula join(Kind k,std::vector<Formula> xs);
    static Formula equal(Linear a,Budget& b);
};
struct Formula::Node {
    Kind kind;
    Linear linear;
    Int divisor;
    std::vector<Formula> children;
};
inline Formula::Formula():node_(std::make_shared<Node>(Node{Kind::False,{},{},{}})){}
inline Kind Formula::kind()const{return node_->kind;}
inline const Linear& Formula::linear()const{return node_->linear;}
inline const Int& Formula::divisor()const{return node_->divisor;}
inline const std::vector<Formula>& Formula::children()const{return node_->children;}
inline Formula Formula::truth(bool v){return Formula(std::make_shared<Node>(Node{v?Kind::True:Kind::False,{},{},{}}));}
inline Formula Formula::le(Linear a,Budget& b){
    a=normalize(std::move(a),b);
    if(a.coefficients.empty())return truth(a.constant.sign()<=0);
    return Formula(std::make_shared<Node>(Node{Kind::Le,std::move(a),{},{}}));
}
inline Formula Formula::divides(Int d,Linear a,Budget& b){
    d=d.abs();fp::require(!d.is_zero(),"zero divisibility modulus");
    fp::checked_integer(d,b);a=normalize(std::move(a),b);
    if(d==Int(1))return truth(true);
    if(a.coefficients.empty())return truth((a.constant%d).is_zero());
    return Formula(std::make_shared<Node>(Node{Kind::Divides,std::move(a),std::move(d),{}}));
}
inline Formula Formula::negate(Formula a){
    if(a.kind()==Kind::True)return truth(false);
    if(a.kind()==Kind::False)return truth(true);
    if(a.kind()==Kind::Not)return a.children()[0];
    return Formula(std::make_shared<Node>(Node{Kind::Not,{},{},{std::move(a)}}));
}
inline Formula Formula::join(Kind k,std::vector<Formula> xs){
    fp::require(k==Kind::And||k==Kind::Or,"boolean join shape");
    std::vector<Formula> kept;
    for(auto& a:xs){
        if(a.kind()==(k==Kind::And?Kind::False:Kind::True))return truth(k==Kind::Or);
        if(a.kind()!=(k==Kind::And?Kind::True:Kind::False))kept.push_back(std::move(a));
    }
    if(kept.empty())return truth(k==Kind::And);
    if(kept.size()==1)return kept[0];
    return Formula(std::make_shared<Node>(Node{k,{},{},std::move(kept)}));
}
inline Formula Formula::equal(Linear a,Budget& b){
    auto n=scale(a,Int(-1),b);return join(Kind::And,{le(std::move(a),b),le(std::move(n),b)});
}

inline void visit(const Formula& f,Budget& b,const std::function<void(const Formula&)>& callback,
                  std::size_t depth=1){
    b.tick();b.depth(depth);
    fp::bounded(f.children().size()<=b.limits().nodes,"formula fanout limit");
    if(f.kind()==Kind::Le||f.kind()==Kind::Divides){
        (void)normalize(f.linear(),b);fp::checked_integer(f.divisor(),b);
    }
    callback(f);
    for(const auto& c:f.children())visit(c,b,callback,depth+1);
}
inline bool same(const Formula& a,const Formula& c,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    fp::bounded(a.children().size()<=b.limits().nodes&&c.children().size()<=b.limits().nodes,"formula fanout limit");
    if(a.kind()==Kind::Le||a.kind()==Kind::Divides){(void)normalize(a.linear(),b);fp::checked_integer(a.divisor(),b);}
    if(c.kind()==Kind::Le||c.kind()==Kind::Divides){(void)normalize(c.linear(),b);fp::checked_integer(c.divisor(),b);}
    if(a.kind()!=c.kind()||!(a.linear()==c.linear())||a.divisor()!=c.divisor()||a.children().size()!=c.children().size())return false;
    for(std::size_t i=0;i<a.children().size();++i)if(!same(a.children()[i],c.children()[i],b,depth+1))return false;
    return true;
}
inline bool evaluate(const Formula& f,const Values& vals,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    switch(f.kind()){
        case Kind::False:return false;
        case Kind::True:return true;
        case Kind::Le:return evaluate(f.linear(),vals,b).sign()<=0;
        case Kind::Divides:return (evaluate(f.linear(),vals,b)%f.divisor()).is_zero();
        case Kind::Not:return !evaluate(f.children()[0],vals,b,depth+1);
        case Kind::And:for(const auto& c:f.children())if(!evaluate(c,vals,b,depth+1))return false;return true;
        case Kind::Or:for(const auto& c:f.children())if(evaluate(c,vals,b,depth+1))return true;return false;
    }throw fp::Error("invalid formula");
}
inline bool contains(const Formula& f,Variable v,Budget& b){
    bool result=false;visit(f,b,[&](const Formula& a){if(!coefficient(a.linear(),v).is_zero())result=true;});return result;
}
using AtomMap = std::function<Formula(const Formula&)>;
inline Formula transform(const Formula& f,const AtomMap& map,Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    if(f.kind()==Kind::Le||f.kind()==Kind::Divides)return map(f);
    if(f.kind()==Kind::True||f.kind()==Kind::False)return f;
    if(f.kind()==Kind::Not)return Formula::negate(transform(f.children()[0],map,b,depth+1));
    std::vector<Formula> children;children.reserve(f.children().size());
    for(const auto& c:f.children())children.push_back(transform(c,map,b,depth+1));
    return Formula::join(f.kind(),std::move(children));
}

struct Plan{
    Int scaling{1},period{1};
    Formula normalized;
    std::vector<Linear> boundaries;
};
// Cooper normalization: y=L*x. Every nonzero coefficient of y becomes
// +/-1 by multiplying the atom (and divisibility modulus) by L/abs(a).
// L|y enforces the image of the original integer domain.
inline Plan plan(const Formula& body,Variable v,Budget& b){
    Plan p;
    visit(body,b,[&](const Formula& a){auto x=coefficient(a.linear(),v);if(!x.is_zero())p.scaling=lcm(p.scaling,x.abs(),b);});
    p.normalized=transform(body,[&](const Formula& a){
        auto x=coefficient(a.linear(),v);
        if(x.is_zero())return a;
        auto k=p.scaling/x.abs();auto t=a.linear();t.coefficients.erase(v);
        t=scale(std::move(t),k,b);t.coefficients.emplace(v,Int(x.sign()));
        return a.kind()==Kind::Le?Formula::le(std::move(t),b):
               Formula::divides(fp::bounded_product(a.divisor(),k,b),std::move(t),b);
    },b);
    p.normalized=Formula::join(Kind::And,{p.normalized,Formula::divides(p.scaling,Linear::variable(v),b)});
    visit(p.normalized,b,[&](const Formula& a){
        auto x=coefficient(a.linear(),v);if(x.is_zero())return;
        fp::require(x.abs()==Int(1),"Cooper normalization invariant");
        if(a.kind()==Kind::Divides)p.period=lcm(p.period,a.divisor(),b);
        else if(a.kind()==Kind::Le){
            auto t=a.linear();t.coefficients.erase(v);
            // +y+t<=0 becomes false at -t+1; -y+t<=0 becomes true at t.
            if(x.sign()>0){t=scale(std::move(t),Int(-1),b);t.constant=fp::checked_integer(t.constant+Int(1),b);}
            b.tick(p.boundaries.size());
            if(std::find(p.boundaries.begin(),p.boundaries.end(),t)==p.boundaries.end()){
                fp::bounded(p.boundaries.size()<b.limits().nodes,"Cooper boundary limit");p.boundaries.push_back(std::move(t));
            }
        }
    });
    return p;
}
inline Formula at(const Formula& f,Variable v,const Linear& y,bool negative_tail,Budget& b){
    return transform(f,[&](const Formula& a){
        auto x=coefficient(a.linear(),v);if(x.is_zero())return a;
        if(negative_tail&&a.kind()==Kind::Le)return Formula::truth(x.sign()>0);
        auto t=a.linear();t.coefficients.erase(v);
        t=add(std::move(t),scale(y,x,b),b);
        return a.kind()==Kind::Le?Formula::le(std::move(t),b):Formula::divides(a.divisor(),std::move(t),b);
    },b);
}
inline std::size_t count_period(const Plan& p,Budget& b){
    // Bound disjunction size before allocating. Never truncate the period.
    fp::bounded(p.period.sign()>0&&p.period.bit_length()<63,"Cooper period exceeds machine enumeration");
    auto n=static_cast<std::uint64_t>(p.period.to_int64());
    fp::bounded(n<=b.limits().assignments && n<=b.limits().nodes && n<=std::numeric_limits<std::size_t>::max(),"Cooper period limit");
    auto count=static_cast<std::size_t>(n);
    fp::bounded(p.boundaries.size()<b.limits().nodes && count<=b.limits().nodes/(p.boundaries.size()+1),"Cooper case limit");
    return count;
}
inline Formula eliminate_plan(const Plan& p,Variable v,Budget& b){
    auto count=count_period(p,b);
    std::vector<Formula> disjuncts;disjuncts.reserve(count*(p.boundaries.size()+1));
    for(std::size_t i=0;i<count;++i){
        b.tick();Int r(static_cast<std::int64_t>(i));
        disjuncts.push_back(at(p.normalized,v,Linear::value(r),true,b));
        for(auto bound:p.boundaries){
            b.tick();bound.constant=fp::checked_integer(bound.constant+r,b);
            disjuncts.push_back(at(p.normalized,v,bound,false,b));
        }
    }
    auto result=Formula::join(Kind::Or,std::move(disjuncts));
    fp::require(!contains(result,v,b),"Cooper output variable escaped");return result;
}

struct Step{
    Variable variable=0;
    bool universal=false;
    Formula input,output;
    Int scaling{1},period{1};
};
struct Elimination{
    fp::Status status=fp::Status::Unknown;
    std::optional<Step> certificate;
    std::string diagnostic;
};
inline Elimination eliminate(const Formula& body,Variable v,bool universal=false,Limits l={}){
    try{
        Budget b(l);
        auto p=plan(universal?Formula::negate(body):body,v,b);
        auto result=eliminate_plan(p,v,b);
        if(universal)result=Formula::negate(std::move(result));
        return {fp::Status::Checked,Step{v,universal,body,std::move(result),p.scaling,p.period},"bounded Cooper equivalence"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),{},e.what()};}
}
inline bool verify(const Formula& original,Variable v,bool universal,const Step& proof,Limits l={}){
    try{
        Budget b(l);if(v!=proof.variable||universal!=proof.universal||!same(original,proof.input,b))return false;
        auto p=plan(universal?Formula::negate(original):original,v,b);
        if(p.scaling!=proof.scaling||p.period!=proof.period)return false;
        auto output=eliminate_plan(p,v,b);
        if(universal)output=Formula::negate(std::move(output));
        return same(output,proof.output,b);
    }catch(const fp::Error&){return false;}
}
using Binder=std::pair<Variable,bool>; // inner-to-outer order, bool=universal
struct QuantifiedResult{
    fp::Status status=fp::Status::Unknown;
    Formula output;
    std::vector<Step> trace;
    std::string diagnostic;
};
inline QuantifiedResult eliminate_prefix(const Formula& body,const std::vector<Binder>& binders,Limits l={}){
    try{
        fp::bounded(binders.size()<=l.nodes,"quantifier count limit");
        Budget b(l);Formula current=body;std::vector<Step> trace;std::set<Variable> seen;
        for(auto binder:binders){
            fp::require(seen.insert(binder.first).second,"quantifier variable IDs must be unique");
            b.tick();auto previous=current;
            auto p=plan(binder.second?Formula::negate(current):current,binder.first,b);
            current=eliminate_plan(p,binder.first,b);
            if(binder.second)current=Formula::negate(std::move(current));
            trace.push_back({binder.first,binder.second,std::move(previous),current,p.scaling,p.period});
        }
        return {fp::Status::Checked,current,std::move(trace),"bounded Cooper prefix equivalence"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),Formula{}, {},e.what()};}
}
inline bool verify_prefix(const Formula& body,const std::vector<Binder>& binders,const QuantifiedResult& result,Limits l={}){
    if(result.status!=fp::Status::Checked||binders.size()!=result.trace.size())return false;
    try{
        Budget b(l);Formula current=body;std::set<Variable> seen;
        for(std::size_t i=0;i<binders.size();++i){
            auto x=binders[i];const auto& proof=result.trace[i];if(!seen.insert(x.first).second)return false;
            if(x.first!=proof.variable||x.second!=proof.universal||!same(current,proof.input,b))return false;
            auto p=plan(x.second?Formula::negate(current):current,x.first,b);
            if(p.scaling!=proof.scaling||p.period!=proof.period)return false;
            current=eliminate_plan(p,x.first,b);
            if(x.second)current=Formula::negate(std::move(current));
            if(!same(current,proof.output,b))return false;
        }return same(current,result.output,b);
    }catch(const fp::Error&){return false;}
}
struct Witness {
    fp::Status status=fp::Status::Unknown;
    std::optional<Int> value;
    std::string diagnostic;
};
// Find a concrete integer witness in the normalized candidates, subject to
// a complete valuation of the other variables. The result is checked directly
// against the ORIGINAL formula, never trusted based on a generated trace.
inline Witness witness(const Formula& body,Variable v,Values vals,Limits l={}){
    try{
        Budget b(l);
        visit(body,b,[&](const Formula& a){
            for(const auto& term:a.linear().coefficients)if(term.first!=v){
                auto i=vals.find(term.first);fp::require(i!=vals.end(),"missing witness parameter");fp::checked_integer(i->second,b);
            }
        });
        auto p=plan(body,v,b);auto count=count_period(p,b);
        std::optional<Int> min;
        for(const auto& q:p.boundaries){auto n=evaluate(q,vals,b);if(!min||n<*min)min=n;}
        auto test=[&](const Int& y)->std::optional<Int>{
            b.tick();fp::checked_integer(y,b);
            if(!(y%p.scaling).is_zero())return {};
            Int x=y/p.scaling;vals.insert_or_assign(v,x);
            if(evaluate(body,vals,b))return x;
            return {};
        };
        std::vector<Int> bounds;for(const auto& q:p.boundaries)bounds.push_back(evaluate(q,vals,b));
        for(std::size_t i=0;i<count;++i){
            Int r(static_cast<std::int64_t>(i));Int y=r;
            if(min)y=fp::checked_integer(r+fp::bounded_product(fp::checked_integer(*min-Int(1)-r,b)/p.period,p.period,b),b);
            if(auto x=test(y))return {fp::Status::Checked,std::move(x),"checked integer witness"};
            for(const auto& n:bounds)if(auto x=test(fp::checked_integer(n+r,b)))return {fp::Status::Checked,std::move(x),"checked integer witness"};
        }
        return {fp::Status::Counterexample,{},"existential formula is false at supplied valuation (Cooper cases exhausted)"};
    }catch(const fp::Error& e){return {e.status()==fp::Status::ResourceLimit?fp::Status::Unknown:e.status(),{},e.what()};}
}

// A proof-producing HOL adapter for existing exact linear and divisibility
// certificate rules. The independent Cooper calculus does not mint FSP1.
inline std::optional<std::vector<Int>> divisibility_weights(const fp::Judgment& j,Budget& b){
    if(j.conclusion.op()!=fp::Op::False||j.assumptions.empty())return {};
    struct Row{fp::Affine value;std::vector<Int> weights;};
    std::vector<Row> rows;std::set<fp::Term> vars;auto n=j.assumptions.size();
    fp::bounded(n<=b.limits().nodes&&n<=1000000/n,"divisibility matrix limit");
    for(const auto& a:j.assumptions){
        if(a.op()!=fp::Op::Equal)return {};
        auto diff=fp::sum(fp::affine(a.args()[0],b),fp::scale(fp::affine(a.args()[1],b),Int(-1),b),b);
        for(const auto& c:diff.coefficients)vars.insert(c.first);
        std::vector<Int> w(n);w[rows.size()]=Int(1);rows.push_back({std::move(diff),std::move(w)});
    }
    auto obstruction=[&](const Row& row){
        Int d;for(const auto& c:row.value.coefficients)d=fp::gcd(d,c.second,b);
        return d.is_zero()?!row.value.constant.is_zero():!(row.value.constant%d).is_zero();
    };
    for(const auto& r:rows)if(obstruction(r))return r.weights;
    for(const auto& v:vars){
        auto coeff=[&](const Row& r){auto i=r.value.coefficients.find(v);return i==r.value.coefficients.end()?Int(0):i->second;};
        auto q=std::find_if(rows.begin(),rows.end(),[&](const Row& r){return !coeff(r).is_zero();});
        if(q==rows.end())continue;
        Row pivot=*q;rows.erase(q);
        for(auto& r:rows){
            auto a=coeff(pivot),c=coeff(r);if(c.is_zero())continue;
            auto d=fp::gcd(a,c,b);a/=d;c/=d;
            r.value=fp::sum(fp::scale(std::move(r.value),a,b),fp::scale(pivot.value,-c,b),b);
            for(std::size_t i=0;i<n;++i){b.tick();r.weights[i]=fp::checked_integer(fp::bounded_product(a,r.weights[i],b)-fp::bounded_product(c,pivot.weights[i],b),b);}
            if(obstruction(r))return r.weights;
        }
    }return {};
}
inline fp::Tactic tactic(){
    return [](const fp::Theory& t,const fp::Judgment& j,const fp::Policy& p,Limits l)->std::optional<fp::Certificate>{
        try{
            if(auto c=fp::run_tactic(fp::linarith(),t,j,p,l))return c;
            Budget b(l);t.validate(j,b);
            auto w=divisibility_weights(j,b);if(!w)return {};
            auto cert=fp::certificate(t,{{fp::Rule::Divisibility,{},fp::certificate_terms(j),{},{},*w}},0,j,l);
            return fp::Kernel().check(t,cert,p,l)?std::optional<fp::Certificate>(std::move(cert)):std::nullopt;
        }catch(const fp::Error&){return {};}
    };
}
} // namespace Henpeck::Presburger
