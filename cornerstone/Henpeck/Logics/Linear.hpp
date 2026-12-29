#pragma once
#include <libproof/Core.hpp>
#include <functional>
namespace henpeck::logics::linear {
namespace fp=Firestone::proof;
// Separate object logic: single-conclusion intuitionistic multiplicative-
// additive linear logic without exponentials or cut. No conversion of these
// proof handles into ordinary HOL theorems (where contraction is admissible).
inline constexpr const char* foundation="Henpeck.IMALL.1";
class Formula {
public:enum class Kind {Atom,One,Tensor,Lolli,With,Plus,Top,Zero};
private:
    Kind kind_;std::vector<Formula> args_;std::string key_;std::size_t depth_;
    Formula(Kind k,std::vector<Formula> args,std::string name={}):kind_(k),args_(std::move(args)),key_(std::to_string(static_cast<unsigned>(kind_))+";"),depth_(1){
        fp::field(key_,name);for(const auto& a:args_){depth_=std::max(depth_,a.depth_+1);fp::bounded(a.key_.size()<=fp::structural_limit-key_.size(),"linear formula size");fp::field(key_,a.key_);fp::bounded(key_.size()<=fp::structural_limit,"linear formula size");}fp::bounded(depth_<=fp::structural_depth,"linear formula depth");
    }
public:
    static Formula atom(std::string name){fp::check_name(name);return Formula(Kind::Atom,{},std::move(name));}
    static Formula one(){return Formula(Kind::One,{});}static Formula top(){return Formula(Kind::Top,{});}static Formula zero(){return Formula(Kind::Zero,{});}
    static Formula binary(Kind k,Formula a,Formula b){fp::require(k==Kind::Tensor||k==Kind::Lolli||k==Kind::With||k==Kind::Plus,"invalid linear connective");return Formula(k,{std::move(a),std::move(b)});}
    Kind kind()const{return kind_;}const auto& args()const{return args_;}const auto& key()const{return key_;}std::size_t depth()const{return depth_;}
    friend bool operator==(const Formula& a,const Formula& b){return a.key_==b.key_;}friend bool operator!=(const Formula& a,const Formula& b){return !(a==b);}friend bool operator<(const Formula& a,const Formula& b){return a.key_<b.key_;}
};
using Context=std::multiset<Formula>;
struct Sequent {Context context;Formula goal;friend bool operator==(const Sequent& a,const Sequent& b){return a.context==b.context&&a.goal==b.goal;}friend bool operator!=(const Sequent& a,const Sequent& b){return !(a==b);}};
enum class Rule {Id,OneR,OneL,TensorR,TensorL,LolliR,LolliL,WithR,WithL1,WithL2,PlusR1,PlusR2,PlusL,TopR,ZeroL};
struct Node {Rule rule;Sequent claim;std::vector<std::size_t> premises;std::optional<Formula> principal;};
struct Certificate {std::string logic=foundation;std::vector<Node> nodes;std::size_t root=0;Sequent claim;};
inline bool remove(Context& ctx,const Formula& f){auto i=ctx.find(f);if(i==ctx.end())return false;ctx.erase(i);return true;}
inline Context merge(Context a,const Context& b){a.insert(b.begin(),b.end());return a;}
inline Context extend(Context a,const Formula& f){a.insert(f);return a;}
class Checker {
public:
    static bool replay(const Certificate& cert,const Sequent& expected,fp::Limits limits={}) {
        try {
            fp::Budget b(limits);if(cert.logic!=foundation||cert.claim!=expected||cert.root>=cert.nodes.size())return false;
            fp::bounded(cert.nodes.size()<=limits.nodes,"linear certificate node limit");
            std::vector<bool> live(cert.nodes.size());live[cert.root]=true;
            for(std::size_t k=cert.nodes.size();k>0;--k){
                b.tick();auto i=k-1;const auto& n=cert.nodes[i];if(!live[i])return false;
                fp::bounded(n.premises.size()<=2&&n.claim.context.size()<=limits.nodes,"linear proof arity/context limit");
                b.depth(n.claim.goal.depth());std::size_t bytes=n.claim.goal.key().size();fp::bounded(bytes<=limits.bytes,"linear formula bytes");
                for(const auto& f:n.claim.context){b.tick();b.depth(f.depth());fp::bounded(f.key().size()<=limits.bytes-bytes,"linear sequent bytes");bytes+=f.key().size();}
                for(auto p:n.premises){b.tick();if(p>=i)return false;live[p]=true;}
            }
            for(const auto& n:cert.nodes){
                b.tick(n.claim.context.size()+1);
                auto shape=[&](std::size_t arity,bool left){return n.premises.size()==arity&&bool(n.principal)==left;};
                auto get=[&](std::size_t x)->const Sequent&{return cert.nodes.at(n.premises.at(x)).claim;};
                const auto& c=n.claim.context;const auto& g=n.claim.goal;using K=Formula::Kind;
                auto remaining=c;
                if(n.principal&&!remove(remaining,*n.principal))return false;
                switch(n.rule){
                case Rule::Id:if(!shape(0,false)||c.size()!=1||*c.begin()!=g)return false;break;
                case Rule::OneR:if(!shape(0,false)||!c.empty()||g.kind()!=K::One)return false;break;
                case Rule::OneL:if(!shape(1,true)||n.principal->kind()!=K::One||get(0)!=Sequent{remaining,g})return false;break;
                case Rule::TensorR:if(!shape(2,false)||g.kind()!=K::Tensor||get(0).goal!=g.args()[0]||get(1).goal!=g.args()[1]||merge(get(0).context,get(1).context)!=c)return false;break;
                case Rule::TensorL:if(!shape(1,true)||n.principal->kind()!=K::Tensor||get(0)!=Sequent{extend(extend(remaining,n.principal->args()[0]),n.principal->args()[1]),g})return false;break;
                case Rule::LolliR:if(!shape(1,false)||g.kind()!=K::Lolli||get(0)!=Sequent{extend(c,g.args()[0]),g.args()[1]})return false;break;
                case Rule::LolliL:{
                    if(!shape(2,true)||n.principal->kind()!=K::Lolli||get(0).goal!=n.principal->args()[0]||get(1).goal!=g)return false;
                    auto cont=get(1).context;if(!remove(cont,n.principal->args()[1])||merge(get(0).context,cont)!=remaining)return false;break;}
                case Rule::WithR:if(!shape(2,false)||g.kind()!=K::With||get(0)!=Sequent{c,g.args()[0]}||get(1)!=Sequent{c,g.args()[1]})return false;break;
                case Rule::WithL1:case Rule::WithL2:if(!shape(1,true)||n.principal->kind()!=K::With||get(0)!=Sequent{extend(remaining,n.principal->args()[n.rule==Rule::WithL1?0:1]),g})return false;break;
                case Rule::PlusR1:case Rule::PlusR2:if(!shape(1,false)||g.kind()!=K::Plus||get(0)!=Sequent{c,g.args()[n.rule==Rule::PlusR1?0:1]})return false;break;
                case Rule::PlusL:if(!shape(2,true)||n.principal->kind()!=K::Plus||get(0)!=Sequent{extend(remaining,n.principal->args()[0]),g}||get(1)!=Sequent{extend(remaining,n.principal->args()[1]),g})return false;break;
                case Rule::TopR:if(!shape(0,false)||g.kind()!=K::Top)return false;break;
                case Rule::ZeroL:if(!shape(0,true)||n.principal->kind()!=K::Zero)return false;break;
                default:return false;
                }
            }
            return cert.nodes[cert.root].claim==expected;
        }catch(const fp::Error&){return false;}catch(const std::out_of_range&){return false;}
    }
};
class Search {
    fp::Budget budget_;std::vector<Node> nodes_;
    using Id=std::optional<std::size_t>;
    Id emit(Rule rule,const Sequent& j,std::vector<std::size_t> premises={},std::optional<Formula> principal={}){
        budget_.tick();fp::bounded(nodes_.size()<budget_.limits().nodes,"linear proof node limit");nodes_.push_back({rule,j,std::move(premises),std::move(principal)});return nodes_.size()-1;
    }
    // Enumerate multiset partitions; every occurrence is assigned once.
    Id split(const Context& c,const std::function<Id(const Context&,const Context&)>& k){
        std::vector<Formula> items(c.begin(),c.end());Context l,r;
        auto walk=[&](auto&& self,std::size_t i)->Id{
            budget_.tick();budget_.depth(i);fp::bounded(i<=fp::structural_depth,"linear partition depth limit");if(i==items.size())return k(l,r);
            l.insert(items[i]);if(auto p=self(self,i+1))return p;remove(l,items[i]);
            r.insert(items[i]);if(auto p=self(self,i+1))return p;remove(r,items[i]);return {};
        };return walk(walk,0);
    }
    Id solve(const Sequent& j,std::size_t depth){
        using K=Formula::Kind;budget_.tick();budget_.depth(depth);fp::bounded(depth<=fp::structural_depth,"linear search depth limit");fp::bounded(j.context.size()<=budget_.limits().nodes,"linear context limit");
        const auto& c=j.context;const auto& g=j.goal;
        if(c.size()==1&&*c.begin()==g)return emit(Rule::Id,j);
        if(g.kind()==K::One&&c.empty())return emit(Rule::OneR,j);
        if(g.kind()==K::Top)return emit(Rule::TopR,j);
        auto one=[&](Rule r,Sequent child,std::optional<Formula> principal={})->Id{
            auto save=nodes_.size();if(auto p=solve(child,depth+1))return emit(r,j,{*p},std::move(principal));nodes_.erase(nodes_.begin()+static_cast<std::ptrdiff_t>(save),nodes_.end());return {};
        };
        auto two=[&](Rule r,Sequent a,Sequent b,std::optional<Formula> principal={})->Id{
            auto save=nodes_.size();if(auto p=solve(a,depth+1))if(auto q=solve(b,depth+1))return emit(r,j,{*p,*q},std::move(principal));nodes_.erase(nodes_.begin()+static_cast<std::ptrdiff_t>(save),nodes_.end());return {};
        };
        for(const auto& f:c){budget_.tick();if(f.kind()==K::Zero)return emit(Rule::ZeroL,j,{},f);}
        if(g.kind()==K::Lolli)return one(Rule::LolliR,{extend(c,g.args()[0]),g.args()[1]});
        if(g.kind()==K::With)return two(Rule::WithR,{c,g.args()[0]},{c,g.args()[1]});
        for(const auto& f:c){
            budget_.tick();auto rest=c;remove(rest,f);
            if(f.kind()==K::One)return one(Rule::OneL,{rest,g},f);
            if(f.kind()==K::Tensor)return one(Rule::TensorL,{extend(extend(rest,f.args()[0]),f.args()[1]),g},f);
            if(f.kind()==K::Plus)return two(Rule::PlusL,{extend(rest,f.args()[0]),g},{extend(rest,f.args()[1]),g},f);
        }
        if(g.kind()==K::Tensor){if(auto p=split(c,[&](const Context& l,const Context& r){return two(Rule::TensorR,{l,g.args()[0]},{r,g.args()[1]});}))return p;}
        if(g.kind()==K::Plus){if(auto p=one(Rule::PlusR1,{c,g.args()[0]}))return p;if(auto p=one(Rule::PlusR2,{c,g.args()[1]}))return p;}
        for(const auto& f:c){
            budget_.tick();auto rest=c;remove(rest,f);
            if(f.kind()==K::With){if(auto p=one(Rule::WithL1,{extend(rest,f.args()[0]),g},f))return p;if(auto p=one(Rule::WithL2,{extend(rest,f.args()[1]),g},f))return p;}
            if(f.kind()==K::Lolli){if(auto p=split(rest,[&](const Context& l,const Context& r){return two(Rule::LolliL,{l,f.args()[0]},{extend(r,f.args()[1]),g},f);}))return p;}
        }
        return {};
    }
public:
    explicit Search(fp::Limits l={}):budget_(l){}
    std::optional<Certificate> prove(Sequent goal){
        budget_=fp::Budget(budget_.limits());nodes_.clear();auto r=solve(goal,1);if(!r)return {};
        Certificate c{foundation,std::move(nodes_),*r,goal};if(!Checker::replay(c,goal,budget_.limits()))return {};return c;
    }
};
}
