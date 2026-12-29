#pragma once
#include <libproof/LibProof.hpp>

namespace Henpeck::algorithms::pattern {
namespace p=Firestone::proof;
using p::Term;using p::Type;using p::Op;using p::Substitution;
using Equation=std::pair<Term,Term>;
using Variables=std::set<Term>;
using Scope=std::vector<Term>;
enum class Status { Solved, Clash, OutsidePattern, ResourceLimit, Invalid };
struct Solution {
    // Idempotent substitution for the original metavariables only;
    // unbound original variables and fresh parameters represent residual
    // degrees of freedom rather than invented constants.
    Substitution bindings;
    Variables parameters;
};
struct Result {Status status;std::optional<Solution> solution;std::string detail;};
struct Spine {Term head;std::vector<Term> args;};
inline Spine spine(Term t,p::Budget& b){
    std::vector<Term> args;
    while(t.op()==Op::Apply){b.tick();args.push_back(t.args()[1]);t=t.args()[0];}
    std::reverse(args.begin(),args.end());return {std::move(t),std::move(args)};
}
inline Term apply(Term head,const std::vector<Term>& args,p::Budget& b){
    for(const auto& a:args){b.tick();head=p::apply(head,a);}return head;
}
inline Term abstract(const std::vector<Term>& args,Term body,p::Budget& b){
    for(auto i=args.rbegin();i!=args.rend();++i)body=p::lambda(*i,body,b);
    return body;
}
inline bool in_scope(const Scope& scope,const Term& t){
    return std::find(scope.begin(),scope.end(),t)!=scope.end();
}
inline bool pattern_args(const std::vector<Term>& args,const Scope& scope){
    Variables used;
    for(const auto& a:args)if(a.op()!=Op::Free||!in_scope(scope,a)||!used.insert(a).second)return false;
    return true;
}
// Eta contraction in the search layer accepts explicitly eta-expanded
// functional bound arguments as well as their eta-short spelling. The
// independent replay below uses eta expansion, not this implementation.
inline bool bound_occurs(const Term& t,std::size_t level,p::Budget& b){
    b.tick();b.depth(t.depth());
    if(t.op()==Op::Bound&&t.index()==level)return true;
    for(const auto& a:t.args())if(bound_occurs(a,level+(p::is_binder(t.op())?1:0),b))return true;
    return false;
}
inline Term eta_short(const Term& t,p::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);std::vector<Term> args;
    for(const auto& a:t.args())args.push_back(eta_short(a,b,depth+1));
    auto rebuilt=p::rebuild(t,std::move(args));
    if(rebuilt.op()==Op::Lambda){
        const auto& body=rebuilt.args()[0];
        if(body.op()==Op::Apply){
            const auto& x=body.args()[1];
            if(x.op()==Op::Bound&&x.index()==0&&!bound_occurs(body.args()[0],0,b))
                return p::shift(body.args()[0],-1,0,b);
        }
    }
    return rebuilt;
}
// Independent beta-eta canonicalizer for equation replay. Function bodies
// are expanded extensionally; heads of neutral applications remain neutral.
inline Term eta_long(const Term& t,p::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    if(t.type().kind()==p::Sort::Arrow){
        auto domain=t.type().children()[0];
        if(t.op()==Op::Lambda)return Term::bind(Op::Lambda,domain,eta_long(t.args()[0],b,depth+1));
        auto body=p::apply(p::shift(t,1,0,b),Term::bound(0,domain));
        return Term::bind(Op::Lambda,domain,eta_long(body,b,depth+1));
    }
    if(t.op()==Op::Apply){
        auto sp=spine(t,b);
        for(auto& a:sp.args)a=eta_long(a,b,depth+1);
        return apply(sp.head,sp.args,b);
    }
    std::vector<Term> a;
    for(const auto& x:t.args())a.push_back(eta_long(x,b,depth+1));
    return p::rebuild(t,std::move(a));
}
inline bool equivalent(const p::Theory& t,const Term& a,const Term& z,p::Budget& b){
    t.validate(a,b);t.validate(z,b);
    return a.type()==z.type()&&eta_long(p::normalize(t,a,b),b)==eta_long(p::normalize(t,z,b),b);
}
inline bool replay_impl(const p::Theory& t,const Variables& metas,const std::vector<Equation>& equations,const Solution& solution,p::Limits limits){
        p::Budget b(limits);Variables allowed=metas,input;
        p::bounded(metas.size()<=limits.nodes&&equations.size()<=limits.nodes&&solution.bindings.size()<=metas.size()&&solution.parameters.size()<=limits.nodes,"pattern problem limit");
        for(const auto& m:metas){b.tick();p::require(m.op()==Op::Free&&!m.contains_local(),"invalid metavariable");t.validate(m,b);}
        for(const auto& e:equations){
            t.validate(e.first,b);t.validate(e.second,b);
            p::require(!e.first.contains_local()&&!e.second.contains_local(),"unresolved elaborator local");
            p::collect_free(e.first,input,b);p::collect_free(e.second,input,b);
        }
        // Input rigid symbols cannot be reclassified as fresh parameters.
        for(const auto& f:solution.parameters){
            b.tick();p::require(f.op()==Op::Free&&!f.contains_local()&&!input.count(f)&&!metas.count(f),"nonfresh parameter");
            t.validate(f,b);allowed.insert(f);
        }
        allowed.insert(input.begin(),input.end());
        for(const auto& kv:solution.bindings){
            b.tick();p::require(metas.count(kv.first)&&kv.first.type()==kv.second.type()&&!kv.second.contains_local(),"invalid substitution binding");
            t.validate(kv.second,b);
            Variables free;p::collect_free(kv.second,free,b);
            for(const auto& f:free)p::require(allowed.count(f)&&!solution.bindings.count(f),"non-idempotent or escaping substitution");
        }
        for(const auto& e:equations){
            b.tick();
            if(!equivalent(t,p::substitute(e.first,solution.bindings,b),p::substitute(e.second,solution.bindings,b),b))return false;
        }
        return true;
}
inline bool replay(const p::Theory& t,const Variables& metas,const std::vector<Equation>& equations,const Solution& solution,p::Limits limits={}){
    try{return replay_impl(t,metas,equations,solution,limits);}catch(const p::Error&){return false;}
}
class Solver {
    struct Pending {Term left,right;Scope scope;};
    struct Clash{};
    struct Outside{};
    const p::Theory& theory_;
    p::Budget budget_;
    Variables original_,metas_,fresh_,used_,locals_;
    Substitution bindings_;
    std::size_t next_=0;
    bool started_=false;
    Term make_fresh(Type type,const char* prefix){
        for(;;){
            budget_.tick();
            p::bounded(next_<budget_.limits().nodes,"pattern fresh variable limit");
            auto v=Term::free(std::string(prefix)+std::to_string(next_++),type);
            if(used_.insert(v).second)return v;
        }
    }
    Term local(Type type){auto v=make_fresh(std::move(type),"$hpLocal");locals_.insert(v);return v;}
    Term parameter(const std::vector<Term>& args,Type result){
        for(auto it=args.rbegin();it!=args.rend();++it)result=Type::arrow(it->type(),result);
        auto v=make_fresh(std::move(result),"$hpParam");metas_.insert(v);fresh_.insert(v);return v;
    }
    Term resolve(const Term& t){return eta_short(p::normalize(theory_,p::substitute(t,bindings_,budget_),budget_),budget_);}
    bool flex(const Term& head)const{return metas_.count(head)&&!bindings_.count(head);}
    bool flexible(const Spine& s,const Scope& scope)const{
        if(!flex(s.head))return false;
        if(!pattern_args(s.args,scope))throw Outside{};
        return true;
    }
    // Pattern declarations may include functional metavariables. A partial
    // application is a valid eta-short pattern; functional equations are
    // expanded by the solver before choosing an inference.
    void validate_pattern(const Term& t,Scope scope,std::size_t depth=1){
        budget_.tick();budget_.depth(depth);
        auto s=spine(t,budget_);if(flexible(s,scope))return;
        if(p::is_binder(t.op())){
            auto v=local(t.binder_type());scope.push_back(v);
            validate_pattern(p::instantiate(t,v,budget_),std::move(scope),depth+1);return;
        }
        if(t.op()==Op::Apply){for(const auto& a:s.args)validate_pattern(a,scope,depth+1);return;}
        for(const auto& a:t.args())validate_pattern(a,scope,depth+1);
    }
    void bind(const Term& key,Term value){
        budget_.tick();p::require(flex(key),"already bound pattern variable");
        value=resolve(value);
        if(key.type()!=value.type()||p::occurs_free(value,key,budget_))throw Clash{};
        theory_.validate(value,budget_);
        Variables free;p::collect_free(value,free,budget_);
        for(const auto& v:free)if(locals_.count(v))throw Clash{};
        Substitution delta{{key,value}};
        for(auto& kv:bindings_)kv.second=p::normalize(theory_,p::substitute(kv.second,delta,budget_),budget_);
        bindings_.emplace(key,std::move(value));
    }
    // Restrict F's permitted arguments to a chosen projection. This is
    // the Miller pruning step, not an arbitrary imitation guess.
    void project(const Spine& f,const std::vector<Term>& keep){
        auto body=apply(parameter(keep,apply(f.head,f.args,budget_).type()),keep,budget_);
        bind(f.head,abstract(f.args,std::move(body),budget_));
    }
    bool prune(const Term& rhs,const Scope& scope,Variables allowed,std::size_t depth=1){
        budget_.tick();budget_.depth(depth);
        auto r=spine(rhs,budget_);
        if(flexible(r,scope)){
            std::vector<Term> keep;for(const auto& a:r.args)if(allowed.count(a))keep.push_back(a);
            if(keep.size()!=r.args.size()){project(r,keep);return true;}
            return false;
        }
        if(p::is_binder(rhs.op())){
            auto v=local(rhs.binder_type());auto extended=scope;extended.push_back(v);allowed.insert(v);
            return prune(p::instantiate(rhs,v,budget_),extended,std::move(allowed),depth+1);
        }
        if(rhs.op()==Op::Free&&in_scope(scope,rhs)&&!allowed.count(rhs))throw Clash{};
        if(rhs.op()==Op::Apply){
            if(in_scope(scope,r.head)&&!allowed.count(r.head))throw Clash{};
            for(const auto& a:r.args)if(prune(a,scope,allowed,depth+1))return true;
            return false;
        }
        for(const auto& a:rhs.args())if(prune(a,scope,allowed,depth+1))return true;
        return false;
    }
    void flex_flex(const Spine& left,const Spine& right,Type result){
        std::vector<Term> common;
        if(left.head==right.head){
            if(left.args.size()!=right.args.size())throw Outside{};
            for(std::size_t i=0;i<left.args.size();++i)if(left.args[i]==right.args[i])common.push_back(left.args[i]);
        }else{
            for(const auto& a:left.args)if(std::find(right.args.begin(),right.args.end(),a)!=right.args.end())common.push_back(a);
        }
        auto h=parameter(common,std::move(result));auto body=apply(h,common,budget_);
        bind(left.head,abstract(left.args,body,budget_));
        if(left.head!=right.head)bind(right.head,abstract(right.args,std::move(body),budget_));
    }
public:
    Solver(const p::Theory& t,Variables metas,p::Limits limits={},Variables reserved={}):theory_(t),budget_(limits),original_(std::move(metas)),metas_(original_),used_(std::move(reserved)){used_.insert(original_.begin(),original_.end());}
    Result solve(const std::vector<Equation>& equations){
        if(started_)return {Status::Invalid,{},"pattern solver instance is single-use"};
        started_=true;
        try{
            p::bounded(original_.size()<=budget_.limits().nodes&&equations.size()<=budget_.limits().nodes,"pattern problem limit");
            for(const auto& v:original_){budget_.tick();p::require(v.op()==Op::Free&&!v.contains_local(),"invalid metavariable");theory_.validate(v,budget_);}
            for(const auto& e:equations){
                theory_.validate(e.first,budget_);theory_.validate(e.second,budget_);
                p::require(!e.first.contains_local()&&!e.second.contains_local(),"unresolved elaborator local");
                p::collect_free(e.first,used_,budget_);p::collect_free(e.second,used_,budget_);
            }
            // Fresh metavariables must also avoid free names introduced by
            // normalization (normally definitions are closed).
            for(const auto& e:equations){
                auto a=resolve(e.first),z=resolve(e.second);
                p::collect_free(a,used_,budget_);p::collect_free(z,used_,budget_);
                validate_pattern(a,{});validate_pattern(z,{});
            }
            std::vector<Pending> todo;
            for(const auto& e:equations)todo.push_back({e.first,e.second,{}});
            while(!todo.empty()){
                budget_.tick();p::bounded(todo.size()<=budget_.limits().nodes,"pattern worklist limit");
                auto item=std::move(todo.back());todo.pop_back();
                auto a=resolve(item.left),z=resolve(item.right);
                if(a.type()!=z.type())throw Clash{};
                if(a==z)continue;
                auto enqueue=[&](Term x,Term y,const Scope& scope){todo.push_back({std::move(x),std::move(y),scope});};
                if(a.type().kind()==p::Sort::Arrow){
                    auto v=local(a.type().children()[0]);item.scope.push_back(v);
                    enqueue(p::apply(a,v),p::apply(z,v),item.scope);continue;
                }
                auto x=spine(a,budget_),y=spine(z,budget_);
                bool xf=flexible(x,item.scope),yf=flexible(y,item.scope);
                if(xf&&yf){flex_flex(x,y,a.type());continue;}
                if(yf){std::swap(a,z);std::swap(x,y);std::swap(xf,yf);}
                if(xf){
                    if(p::occurs_free(z,x.head,budget_))throw Clash{};
                    Variables allowed(x.args.begin(),x.args.end());
                    // Restart after pruning a flexible dependency, so stale
                    // terms/positions never drive the next inference.
                    if(prune(z,item.scope,std::move(allowed))){enqueue(a,z,item.scope);continue;}
                    bind(x.head,abstract(x.args,z,budget_));continue;
                }
                if(a.op()!=z.op()||a.args().empty()||a.args().size()!=z.args().size())throw Clash{};
                if(p::is_binder(a.op())){
                    if(a.binder_type()!=z.binder_type())throw Clash{};
                    auto v=local(a.binder_type());item.scope.push_back(v);
                    enqueue(p::instantiate(a,v,budget_),p::instantiate(z,v,budget_),item.scope);continue;
                }
                if(a.op()==Op::Apply){
                    if(x.head!=y.head||x.args.size()!=y.args.size())throw Clash{};
                    for(std::size_t i=0;i<x.args.size();++i)enqueue(x.args[i],y.args[i],item.scope);
                }else for(std::size_t i=0;i<a.args().size();++i)enqueue(a.args()[i],z.args()[i],item.scope);
            }
            Solution solution;
            for(const auto& kv:bindings_)if(original_.count(kv.first))solution.bindings.emplace(kv);
            for(const auto& v:fresh_)if(!bindings_.count(v))solution.parameters.insert(v);
            p::require(replay_impl(theory_,original_,equations,solution,budget_.limits()),"pattern substitution failed independent replay");
            return {Status::Solved,std::move(solution),"beta-eta equation reconstruction passed"};
        }catch(const Clash&){return {Status::Clash,{},"rigid clash, occurs check or escaping binder"};}
        catch(const Outside&){return {Status::OutsidePattern,{},"metavariable arguments must be distinct bound variables"};}
        catch(const p::Error& e){return {e.status()==p::Status::ResourceLimit?Status::ResourceLimit:Status::Invalid,{},e.what()};}
    }
};
inline Result unify(const p::Theory& t,const Variables& metas,const std::vector<Equation>& equations,p::Limits limits={}){
    return Solver(t,metas,limits).solve(equations);
}
// Transactional adapter for the existing elaborator's metavariable context.
// Remaining fresh parameter declarations stay unsolved, just as ordinary
// unsolved metavariables do; finalize still rejects unresolved holes.
inline Result unify_into(const p::Theory& t,p::Metavariables& metas,const std::vector<Equation>& equations,p::Limits limits={}){
    try{
        p::Budget b(limits);Variables open;
        for(const auto& v:metas.declarations())if(!metas.bindings().count(v))open.insert(v);
        std::vector<Equation> eqs;
        for(const auto& e:equations)eqs.emplace_back(metas.resolve(e.first,b),metas.resolve(e.second,b));
        // Reserve even the rigid names used by unrelated, already-solved
        // metavariables. Introducing a fresh parameter must never turn an
        // old binding's rigid free name into an unresolved hole.
        Variables reserved=metas.declarations();
        for(const auto& kv:metas.bindings())p::collect_free(kv.second,reserved,b);
        auto r=Solver(t,open,limits,std::move(reserved)).solve(eqs);if(!r.solution)return r;
        auto trial=metas;
        for(const auto& v:r.solution->parameters)trial.declare(v.symbol(),v.type());
        for(const auto& kv:r.solution->bindings)trial.bind(t,kv.first,kv.second,b);
        metas=std::move(trial);return r;
    }catch(const p::Error& e){return {e.status()==p::Status::ResourceLimit?Status::ResourceLimit:Status::Invalid,{},e.what()};}
}
}
