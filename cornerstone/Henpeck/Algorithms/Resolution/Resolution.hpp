#pragma once
#include "../../Solvers/SatProof.hpp"
namespace Henpeck::algorithms::resolution {
namespace p=Firestone::proof;
using p::Term; using p::Type; using p::Op; using p::Substitution;
struct Literal {
    bool positive;
    Term atom;
    friend bool operator==(const Literal& a,const Literal& b){return a.positive==b.positive&&a.atom==b.atom;}
    friend bool operator<(const Literal& a,const Literal& b){return a.atom==b.atom?a.positive<b.positive:a.atom<b.atom;}
};
using Clause=std::vector<Literal>;
using Position=std::vector<std::size_t>;
enum class Rule { Input, Resolve, Factor, EqualityResolve, Superpose };
struct Step {
    Rule rule=Rule::Input;
    std::size_t left=0,right=0,i=0,j=0;
    bool reverse=false;
    Position position;
    Clause clause;
};
struct Certificate {std::vector<Step> steps;std::size_t root=0;};
struct Result {
    p::Status status=p::Status::Unknown;
    std::optional<Certificate> certificate;
    std::string detail;
};
struct Caps {std::size_t clauses=256,literals=64;};

inline bool object_sort(const Type& t){return t.kind()!=p::Sort::Arrow&&t.kind()!=p::Sort::Bool;}
inline bool object(const Term& t,p::Budget& b);
inline bool named_application(const Term& t,p::Budget& b){
    const Term* head=&t;
    while(head->op()==Op::Apply){b.tick();if(!object(head->args()[1],b))return false;head=&head->args()[0];}
    return head->op()==Op::Constant;
}
inline bool object(const Term& t,p::Budget& b){
    b.tick(); b.depth(t.depth());
    if(!object_sort(t.type())||t.contains_local())return false;
    return t.op()==Op::Free||t.op()==Op::Number||named_application(t,b);
}
inline bool atom(const Term& t,p::Budget& b){
    b.tick();
    if(t.type()!=Type::boolean()||t.contains_local())return false;
    if(t.op()==Op::Equal)return object(t.args()[0],b)&&object(t.args()[1],b);
    return named_application(t,b);
}
inline void validate(const p::Theory& t,const Clause& c,p::Budget& b,Caps caps={}){
    p::bounded(c.size()<=std::min(caps.literals,b.limits().nodes),"resolution literal limit");
    std::size_t bytes=0;
    for(const auto& l:c){b.tick();t.proposition(l.atom,b);p::require(atom(l.atom,b),"unsupported first-order atom");p::bounded(l.atom.key().size()<=b.limits().bytes-bytes,"clause byte limit");bytes+=l.atom.key().size();}
}
inline std::set<Term> variables(const Clause& c,p::Budget& b){
    std::set<Term> vars;for(const auto& l:c)p::collect_free(l.atom,vars,b);return vars;
}
inline Clause replace_variables(const Clause& c,const Substitution& s,p::Budget& b){
    Clause r;for(const auto& l:c)r.push_back({l.positive,p::substitute(l.atom,s,b)});return r;
}
inline Clause sorted(Clause c){std::sort(c.begin(),c.end());c.erase(std::unique(c.begin(),c.end()),c.end());return c;}
struct Canonical {Clause clause;Substitution renaming;};
inline Canonical canonical(const Clause& c,p::Budget& b){
    Substitution rho;std::size_t i=0;
    for(const auto& v:variables(c,b))rho.emplace(v,Term::free("$c"+std::to_string(i++),v.type()));
    return {sorted(replace_variables(c,rho,b)),std::move(rho)};
}
inline bool tautology(const Clause& c){
    for(std::size_t i=1;i<c.size();++i)if(c[i-1].atom==c[i].atom&&c[i-1].positive!=c[i].positive)return true;
    return false;
}
inline Substitution apart(const Clause& c,char side,p::Budget& b){
    Substitution r;std::size_t i=0;
    for(const auto& v:variables(c,b))r.emplace(v,Term::free(std::string("$")+side+std::to_string(i++),v.type()));
    return r;
}

// Robinson, with idempotent composition, occurs and sort checks. Only
// nonfunctional free variables are flexible; all named symbols are rigid.
inline std::optional<Substitution> unify(Term a,Term z,p::Budget& b){
    if((!object(a,b)&&!atom(a,b))||(!object(z,b)&&!atom(z,b)))return {};
    std::vector<std::pair<Term,Term>> todo{{std::move(a),std::move(z)}};
    Substitution out;
    while(!todo.empty()){
        b.tick();p::bounded(todo.size()<=b.limits().nodes,"unification worklist limit");
        auto pair=todo.back();todo.pop_back();
        auto x=p::substitute(pair.first,out,b),y=p::substitute(pair.second,out,b);
        if(x==y)continue;
        if(x.type()!=y.type())return {};
        if(y.op()==Op::Free&&x.op()!=Op::Free)std::swap(x,y);
        if(x.op()==Op::Free){
            if(!object_sort(x.type())||p::occurs_free(y,x,b))return {};
            // No lambda or open bound term can enter this sorted fragment.
            if(!object(y,b))return {};
            Substitution delta{{x,y}};
            for(auto& row:out)row.second=p::substitute(row.second,delta,b);
            out.emplace(x,y);continue;
        }
        if(x.op()!=y.op()||x.args().empty()||x.args().size()!=y.args().size()||p::is_binder(x.op()))return {};
        for(std::size_t k=0;k<x.args().size();++k)todo.emplace_back(x.args()[k],y.args()[k]);
    }
    return out;
}
inline const Term& at(const Term& t,const Position& pos){
    const Term* x=&t;for(auto i:pos){p::require(i<x->args().size(),"superposition position out of range");x=&x->args()[i];}return *x;
}
inline Term replace(const Term& t,const Position& pos,std::size_t n,const Term& value,p::Budget& b){
    b.tick();b.depth(n+1);if(n==pos.size()){p::require(t.type()==value.type(),"superposition type mismatch");return value;}
    auto args=t.args();p::require(pos[n]<args.size(),"superposition position out of range");
    args[pos[n]]=replace(args[pos[n]],pos,n+1,value,b);return p::rebuild(t,std::move(args));
}
inline void positions(const Term& t,Position& path,std::vector<Position>& out,p::Budget& b){
    b.tick();b.depth(path.size()+1);
    // Variable positions and partial function heads are excluded.
    if(!path.empty()&&object_sort(t.type())&&t.op()!=Op::Free){p::bounded(out.size()<b.limits().nodes,"position limit");out.push_back(path);}
    for(std::size_t i=0;i<t.args().size();++i){path.push_back(i);positions(t.args()[i],path,out,b);path.pop_back();}
}
struct Inference {
    Clause left,right,result;
    Substitution left_rename,right_rename,mgu,result_rename;
};

// Checker and searcher share only the local calculus rule implementation.
// Search output is never trusted: replay computes every consequent anew.
inline std::optional<Inference> infer(const Step& s,const Clause& lhs,const Clause& rhs,p::Budget& b){
    b.tick();
    if(s.rule==Rule::Input||s.i>=lhs.size())return {};
    const bool binary=s.rule==Rule::Resolve||s.rule==Rule::Superpose;
    if(!binary&&(s.right!=0||s.reverse||!s.position.empty()))return {};
    if(s.rule==Rule::Resolve&&(s.reverse||!s.position.empty()))return {};
    if(binary&&s.j>=rhs.size())return {};
    Inference d;
    d.left_rename=apart(lhs,'a',b);d.left=replace_variables(lhs,d.left_rename,b);
    if(binary){d.right_rename=apart(rhs,'b',b);d.right=replace_variables(rhs,d.right_rename,b);}
    const auto& a=d.left[s.i];
    std::optional<Substitution> u;
    Clause raw;
    auto append_except=[&](const Clause& c,std::size_t skip){for(std::size_t k=0;k<c.size();++k)if(k!=skip)raw.push_back(c[k]);};
    switch(s.rule){
    case Rule::Input:return {};
    case Rule::Resolve:{
        const auto& z=d.right[s.j];if(a.positive==z.positive)return {};
        u=unify(a.atom,z.atom,b);append_except(d.left,s.i);append_except(d.right,s.j);break;
    }
    case Rule::Factor:
        if(s.j>=d.left.size()||s.i==s.j||a.positive!=d.left[s.j].positive)return {};
        u=unify(a.atom,d.left[s.j].atom,b);append_except(d.left,s.j);break;
    case Rule::EqualityResolve:
        if(a.positive||a.atom.op()!=Op::Equal||s.j!=0)return {};
        u=unify(a.atom.args()[0],a.atom.args()[1],b);append_except(d.left,s.i);break;
    case Rule::Superpose:{
        if(!a.positive||a.atom.op()!=Op::Equal||s.position.empty())return {};
        const auto& z=d.right[s.j];const auto& source=a.atom.args()[s.reverse?1:0];const auto& dest=a.atom.args()[s.reverse?0:1];
        const auto& sub=at(z.atom,s.position);
        if(sub.op()==Op::Free||!object_sort(sub.type())||source.op()==Op::Free)return {};
        u=unify(source,sub,b);
        if(!u)return {};
        append_except(d.left,s.i);
        for(std::size_t k=0;k<d.right.size();++k)raw.push_back(k==s.j?Literal{z.positive,replace(z.atom,s.position,0,dest,b)}:d.right[k]);
        break;
    }}
    if(!u)return {};
    d.mgu=std::move(*u);
    auto canon=canonical(replace_variables(raw,d.mgu,b),b);
    d.result=std::move(canon.clause);d.result_rename=std::move(canon.renaming);
    return d;
}
inline bool replay_impl(const p::Theory& t,const std::vector<Clause>& input,const Certificate& cert,p::Limits limits,Caps caps){
        p::Budget b(limits);
        p::bounded(input.size()<=caps.clauses&&cert.steps.size()<=std::min(caps.clauses,limits.nodes),"resolution node limit");
        if(cert.steps.empty()||cert.root>=cert.steps.size())return false;
        std::vector<Clause> in;for(const auto& c:input){validate(t,c,b,caps);in.push_back(canonical(c,b).clause);}
        std::size_t bytes=0;
        for(std::size_t k=0;k<cert.steps.size();++k){
            const auto& s=cert.steps[k];validate(t,s.clause,b,caps);
            p::bounded(s.position.size()<=limits.depth,"superposition path limit");
            for(const auto& l:s.clause){p::bounded(l.atom.key().size()<=limits.bytes-bytes,"certificate byte limit");bytes+=l.atom.key().size();}
            if(s.rule==Rule::Input){if(s.left>=in.size()||s.right||s.i||s.j||s.reverse||!s.position.empty()||s.clause!=in[s.left])return false;continue;}
            if(s.left>=k)return false;
            const bool binary=s.rule==Rule::Resolve||s.rule==Rule::Superpose;
            if(binary&&s.right>=k)return false;
            if(!binary&&s.rule!=Rule::Factor&&s.rule!=Rule::EqualityResolve)return false;
            auto got=infer(s,cert.steps[s.left].clause,binary?cert.steps[s.right].clause:Clause{},b);
            if(!got||got->result!=s.clause)return false;
        }
        return cert.steps[cert.root].clause.empty();
}
inline bool replay(const p::Theory& t,const std::vector<Clause>& input,const Certificate& cert,p::Limits limits={},Caps caps={}){
    try{return replay_impl(t,input,cert,limits,caps);}catch(const p::Error&){return false;}
}
inline Result saturate(const p::Theory& theory,const std::vector<Clause>& input,p::Limits limits={},Caps caps={}){
    try{
        p::Budget b(limits);Certificate cert;std::set<Clause> seen;std::size_t bytes=0;
        p::bounded(input.size()<=caps.clauses,"resolution input count");
        auto add=[&](Step s){
            b.tick();validate(theory,s.clause,b,caps);
            if(tautology(s.clause)||seen.count(s.clause))return false;
            p::bounded(cert.steps.size()<std::min(caps.clauses,limits.nodes),"resolution saturation clause limit");
            for(const auto& l:s.clause){p::bounded(l.atom.key().size()<=limits.bytes-bytes,"certificate byte limit");bytes+=l.atom.key().size();}
            seen.insert(s.clause);cert.steps.push_back(std::move(s));
            if(cert.steps.back().clause.empty()){cert.root=cert.steps.size()-1;return true;}return false;
        };
        auto finish=[&](){p::require(replay_impl(theory,input,cert,limits,caps),"resolution replay failed");return Result{p::Status::Checked,std::move(cert),"clausal refutation replayed"};};
        for(std::size_t i=0;i<input.size();++i){validate(theory,input[i],b,caps);if(add({Rule::Input,i,0,0,0,false,{},canonical(input[i],b).clause}))return finish();}
        auto propose=[&](Step s){
            const auto lhs=cert.steps[s.left].clause;
            const auto rhs=(s.rule==Rule::Resolve||s.rule==Rule::Superpose)?cert.steps[s.right].clause:Clause{};
            auto d=infer(s,lhs,rhs,b);
            if(!d)return false;
            s.clause=std::move(d->result);return add(std::move(s));
        };
        auto pair=[&](std::size_t l,std::size_t r){
            // Copy parent clauses so insertion cannot invalidate references.
            auto a=cert.steps[l].clause,z=cert.steps[r].clause;
            for(std::size_t i=0;i<a.size();++i)for(std::size_t j=0;j<z.size();++j){
                b.tick();
                if(a[i].positive!=z[j].positive&&propose({Rule::Resolve,l,r,i,j,false,{},{}}))return true;
                if(a[i].positive&&a[i].atom.op()==Op::Equal){
                    std::vector<Position> pp;Position path;positions(z[j].atom,path,pp,b);
                    for(const auto& pos:pp)for(bool reverse:{false,true})
                        if(propose({Rule::Superpose,l,r,i,j,reverse,pos,{}}))return true;
                }
            }
            return false;
        };
        for(std::size_t n=0;n<cert.steps.size();++n){
            auto c=cert.steps[n].clause;
            for(std::size_t i=0;i<c.size();++i){
                if(!c[i].positive&&c[i].atom.op()==Op::Equal&&propose({Rule::EqualityResolve,n,0,i,0,false,{},{}}))return finish();
                for(std::size_t j=i+1;j<c.size();++j)if(c[i].positive==c[j].positive&&propose({Rule::Factor,n,0,i,j,false,{},{}}))return finish();
            }
            for(std::size_t m=0;m<=n;++m){if(pair(n,m))return finish();if(m!=n&&pair(m,n))return finish();}
        }
        return {p::Status::Unknown,{},"saturated supported fragment; not a model"};
    }catch(const p::Error& e){return {e.status(),{},e.what()};}
}

inline Term literal_term(const Literal& l){return l.positive?l.atom:p::negate(l.atom);}
inline Term clause_term(const Clause& c){
    if(c.empty())return Term::truth(false);
    auto t=literal_term(c.back());
    for(std::size_t i=c.size()-1;i>0;--i)t=p::disjunction(literal_term(c[i-1]),t);
    return t;
}
inline Term closure(const Clause& c,p::Budget& b){
    auto result=clause_term(c);auto vars=variables(c,b);
    for(auto i=vars.rbegin();i!=vars.rend();++i)result=p::forall(*i,result,b);
    return result;
}
// Independent HOL proof construction from clausal derivations. The
// certificate's context consists of exactly the supplied canonical universal
// clauses. General clausification/Skolemization is deliberately not trusted.
inline std::optional<p::Certificate> hol_refutation(const p::Theory& t,const std::vector<Clause>& input,const Certificate& proof,p::Policy policy={},p::Limits limits={},Caps caps={}){
    if(!policy.allow_classical||t.logic()!=p::Logic::ClassicalHOL||!replay(t,input,proof,limits,caps))return {};
    try{
        p::Budget b(limits);p::ProofBuilder builder;
        auto add=[&](p::ProofNode n){b.tick();p::bounded(builder.nodes().size()<limits.nodes,"HOL proof node limit");return builder.add(std::move(n));};
        p::Context context;std::vector<p::ProofId> ids;
        for(const auto& c:input)context.insert(closure(canonical(c,b).clause,b));
        for(std::size_t k=0;k<proof.steps.size();++k){
            const auto& s=proof.steps[k];
            if(s.rule==Rule::Input){ids.push_back(add({p::Rule::Assume,{}, {closure(s.clause,b)}}));continue;}
            const bool binary=s.rule==Rule::Resolve||s.rule==Rule::Superpose;
            const auto &lhs=proof.steps[s.left].clause;
            const auto rhs=binary?proof.steps[s.right].clause:Clause{};
            auto d=infer(s,lhs,rhs,b);p::require(bool(d),"HOL inference reconstruction failed");
            auto transform=[&](const Term& x){return p::substitute(p::substitute(x,d->mgu,b),d->result_rename,b);};
            auto instantiate_parent=[&](std::size_t parent,const Clause& c,const Substitution& rho){
                auto id=ids[parent];
                for(const auto& v:variables(c,b))id=add({p::Rule::ForallElim,{id},{transform(rho.at(v))}});
                auto c1=replace_variables(c,rho,b);auto c2=replace_variables(replace_variables(c1,d->mgu,b),d->result_rename,b);
                return std::pair<Term,p::ProofId>{clause_term(c2),id};
            };
            std::map<Term,p::ProofId> antecedents;
            auto l=instantiate_parent(s.left,lhs,d->left_rename);antecedents.emplace(l.first,l.second);
            if(binary){auto r=instantiate_parent(s.right,rhs,d->right_rename);antecedents.emplace(r.first,r.second);}
            const auto& selected=d->left[s.i];
            if(s.rule==Rule::EqualityResolve){
                auto eq=transform(selected.atom);auto x=eq.args()[0];antecedents.emplace(eq,add({p::Rule::Refl,{}, {x}}));
            }else if(s.rule==Rule::Superpose){
                auto eq=transform(selected.atom);auto eq_id=add({p::Rule::Assume,{}, {eq}});
                if(s.reverse)eq_id=add({p::Rule::Sym,{eq_id}});
                auto original=transform(literal_term(d->right[s.j]));
                const auto& source=eq.args()[s.reverse?1:0];
                const auto& dest=eq.args()[s.reverse?0:1];
                auto v=p::fresh_variable({{eq,original},original},source.type(),b);
                auto pos=s.position;if(!d->right[s.j].positive)pos.insert(pos.begin(),0);
                auto predicate=p::lambda(v,replace(original,pos,0,v,b),b);
                auto modified=replace(original,pos,0,dest,b);
                auto ass=add({p::Rule::Assume,{}, {original}});
                auto result=add({p::Rule::EqSubst,{eq_id,ass},{predicate}});
                result=add({p::Rule::ImpIntro,{result},{original}});
                result=add({p::Rule::ImpIntro,{result},{eq}});
                antecedents.emplace(p::implies(eq,p::implies(original,modified)),result);
            }
            p::Judgment j{{},clause_term(s.clause)};
            for(const auto& q:antecedents)j.assumptions.insert(q.first);
            auto rup=henpeck::solvers::sat::generate_rup(j,b);if(!rup)return {};
            auto id=add({p::Rule::RUP,{},p::certificate_terms(j),{},std::move(*rup)});
            for(const auto& q:j.assumptions)id=add({p::Rule::ImpIntro,{id},{q}});
            for(auto it=j.assumptions.rbegin();it!=j.assumptions.rend();++it)id=add({p::Rule::ImpElim,{id,antecedents.at(*it)}});
            auto vs=variables(s.clause,b);
            for(auto it=vs.rbegin();it!=vs.rend();++it)id=add({p::Rule::ForallIntro,{id},{*it}});
            ids.push_back(id);
        }
        auto id=add({p::Rule::Weaken,{ids[proof.root]},std::vector<Term>(context.begin(),context.end())});
        auto cert=p::compact_certificate(t,builder.nodes(),id,{context,Term::truth(false)},limits);
        if(!p::Kernel().check(t,cert,policy,limits))return {};
        return cert;
    }catch(const p::Error&){return {};}
}

struct ClosedClause {Clause literals;std::vector<Term> parameters;Term body;};
inline std::optional<ClosedClause> closed_clause(const Term& formula,p::Budget& b){
    std::set<Term> free;p::collect_free(formula,free,b);if(!free.empty())return {};
    auto current=formula;std::vector<Term> vars;
    while(current.op()==Op::Forall){
        b.tick();if(!object_sort(current.binder_type()))return {};
        auto v=Term::free("$src"+std::to_string(vars.size()),current.binder_type());
        vars.push_back(v);current=p::instantiate(current,v,b);
    }
    Clause raw;std::vector<Term> todo{current};
    while(!todo.empty()){
        b.tick();auto x=todo.back();todo.pop_back();
        if(x.op()==Op::Or){todo.push_back(x.args()[1]);todo.push_back(x.args()[0]);continue;}
        if(x.op()==Op::False)continue;
        bool positive=x.op()!=Op::Not;
        if(!positive)x=x.args()[0];
        if(!atom(x,b))return {};
        raw.push_back({positive,x});
    }
    return ClosedClause{std::move(raw),std::move(vars),current};
}
// Exact CNF for the propositional matrix of a leading universal prefix.
// The clauses are proposals: each is separately derived from the typed
// original assumption by ForallElim, RUP and ForallIntro below.
using ClauseMatrix=std::vector<Clause>;
namespace detail {
struct UnsupportedMatrix : p::Error {
    UnsupportedMatrix() : p::Error("unsupported first-order clause matrix atom") {}
};
}
inline ClauseMatrix clausify(const Term& x,bool positive,p::Budget& b,Caps caps,std::size_t depth=1){
    b.tick();b.depth(depth);
    const auto cap=std::min(caps.clauses,b.limits().nodes);
    const auto combine=[&](ClauseMatrix a,ClauseMatrix z,bool conjunction){
        if(conjunction){
            p::bounded(a.size()<=cap&&z.size()<=cap-a.size(),"CNF conjunction limit");
            std::size_t bytes=0;
            for(const auto* matrix:{&a,&z})for(const auto& clause:*matrix)for(const auto& l:clause){
                b.tick();p::bounded(l.atom.key().size()<=b.limits().bytes-bytes,"CNF byte limit");bytes+=l.atom.key().size();
            }
            a.insert(a.end(),std::make_move_iterator(z.begin()),std::make_move_iterator(z.end()));return a;
        }
        ClauseMatrix out;std::size_t bytes=0;
        p::bounded(a.empty()||z.size()<=cap/a.size(),"CNF distribution limit");
        for(const auto& l:a)for(const auto& r:z){
            b.tick();p::bounded(l.size()<=caps.literals&&r.size()<=caps.literals-l.size(),"CNF literal limit");
            auto c=l;c.insert(c.end(),r.begin(),r.end());c=sorted(std::move(c));
            if(!tautology(c)){
                for(const auto& l:c){b.tick();p::bounded(l.atom.key().size()<=b.limits().bytes-bytes,"CNF byte limit");bytes+=l.atom.key().size();}
                out.push_back(std::move(c));
            }
        }
        return out;
    };
    if(x.op()==Op::True||x.op()==Op::False){
        if((x.op()==Op::True)==positive)return {};
        p::bounded(cap>0,"CNF leaf limit");
        return {Clause{}};
    }
    if(x.op()==Op::Not)return clausify(x.args()[0],!positive,b,caps,depth+1);
    if(x.op()==Op::And||x.op()==Op::Or||x.op()==Op::Imp){
        auto a=clausify(x.args()[0],x.op()==Op::Imp?!positive:positive,b,caps,depth+1);
        auto z=clausify(x.args()[1],positive,b,caps,depth+1);
        return combine(std::move(a),std::move(z),(x.op()==Op::And)==positive);
    }
    if(x.op()==Op::Equal&&x.args()[0].type()==Type::boolean()){
        // Boolean iff or exclusive-or, both expressed as two disjunctions.
        auto l1=clausify(x.args()[0],!positive,b,caps,depth+1);
        auto r1=clausify(x.args()[1],true,b,caps,depth+1);
        auto l2=clausify(x.args()[0],positive,b,caps,depth+1);
        auto r2=clausify(x.args()[1],false,b,caps,depth+1);
        return combine(combine(std::move(l1),std::move(r1),false),combine(std::move(l2),std::move(r2),false),true);
    }
    if(!atom(x,b))throw detail::UnsupportedMatrix{};
    p::bounded(cap>0&&caps.literals>0,"CNF leaf limit");
    return {{{positive,x}}};
}
struct ClosedCNF {ClauseMatrix clauses;std::vector<Term> parameters;};
inline std::optional<ClosedCNF> closed_cnf(const Term& formula,p::Budget& b,Caps caps={}){
    std::set<Term> free;p::collect_free(formula,free,b);if(!free.empty())return {};
    auto current=formula;std::vector<Term> vars;
    while(current.op()==Op::Forall){
        b.tick();if(!object_sort(current.binder_type()))return {};
        auto v=Term::free("$src"+std::to_string(vars.size()),current.binder_type());
        vars.push_back(v);current=p::instantiate(current,v,b);
    }
    try{return ClosedCNF{clausify(current,true,b,caps),std::move(vars)};}
    catch(const detail::UnsupportedMatrix&){return {};}
}
inline std::optional<p::Certificate> prove_hol(const p::Theory& t,const p::Judgment& goal,const p::Policy& policy,p::Limits limits={},Caps caps={}){
    if(goal.conclusion.op()!=Op::False||!policy.allow_classical||t.logic()!=p::Logic::ClassicalHOL)return {};
    try{
        p::Budget b(limits);t.validate(goal,b);
        std::vector<Clause> clauses;std::map<Term,p::ProofId> canonical_inputs;p::ProofBuilder builder;
        auto add=[&](p::ProofNode n){b.tick();p::bounded(builder.nodes().size()<limits.nodes,"HOL proof node limit");return builder.add(std::move(n));};
        for(const auto& assumption:goal.assumptions){
            // A refutation of the supported subset can be weakened to the
            // exact original context. Never turn unsupported formulas into
            // new atoms or universally close an open assumption.
            auto parsed=closed_cnf(assumption,b,caps);if(!parsed)continue;
            for(const auto& clause:parsed->clauses){
            p::bounded(clauses.size()<std::min(caps.clauses,limits.nodes),"CNF input clause limit");
            validate(t,clause,b,caps);auto canon=canonical(clause,b);
            clauses.push_back(clause);
            auto proof=add({p::Rule::Assume,{}, {assumption}});
            auto body=assumption;
            for(const auto& v:parsed->parameters){
                auto i=canon.renaming.find(v);
                auto w=i==canon.renaming.end()?v:i->second;
                proof=add({p::Rule::ForallElim,{proof},{w}});
                body=p::instantiate(body,w,b);
            }
            p::Judgment j{{body},clause_term(canon.clause)};
            auto rup=henpeck::solvers::sat::generate_rup(j,b);if(!rup)return {};
            auto id=add({p::Rule::RUP,{},p::certificate_terms(j),{},std::move(*rup)});
            id=add({p::Rule::ImpIntro,{id},{body}});
            id=add({p::Rule::ImpElim,{id,proof}});
            auto vars=variables(canon.clause,b);
            for(auto i=vars.rbegin();i!=vars.rend();++i)id=add({p::Rule::ForallIntro,{id},{*i}});
            canonical_inputs.emplace(closure(canon.clause,b),id);
            }
        }
        auto r=saturate(t,clauses,limits,caps);if(!r.certificate)return {};
        auto refutation=hol_refutation(t,clauses,*r.certificate,policy,limits,caps);if(!refutation)return {};
        const auto offset=builder.nodes().size();
        for(auto node:refutation->nodes){for(auto& x:node.premises)x+=offset;add(std::move(node));}
        auto id=offset+refutation->root;
        for(const auto& a:refutation->claim.assumptions)id=add({p::Rule::ImpIntro,{id},{a}});
        for(auto i=refutation->claim.assumptions.rbegin();i!=refutation->claim.assumptions.rend();++i)id=add({p::Rule::ImpElim,{id,canonical_inputs.at(*i)}});
        id=add({p::Rule::Weaken,{id},std::vector<Term>(goal.assumptions.begin(),goal.assumptions.end())});
        auto cert=p::compact_certificate(t,builder.nodes(),id,goal,limits);
        if(!p::Kernel().check(t,cert,policy,limits))return {};
        return cert;
    }catch(const p::Error&){return {};}
}
inline p::Tactic tactic(Caps caps={}){
    return [caps](const p::Theory& t,const p::Judgment& j,const p::Policy& policy,p::Limits l)->std::optional<p::Certificate>{
        if(j.conclusion.op()==Op::False)return prove_hol(t,j,policy,l,caps);
        if(t.logic()!=p::Logic::ClassicalHOL||!policy.allow_classical)return {};
        try{
            p::Budget b(l);auto neg=p::negate(j.conclusion);auto g=j.assumptions;g.insert(neg);
            auto local=l;local.steps/=2;
            auto refutation=prove_hol(t,{g,Term::truth(false)},policy,local,caps);
            if(!refutation)return {};
            p::ProofBuilder builder;for(auto n:refutation->nodes)builder.add(std::move(n));
            auto discharged=builder.add({p::Rule::NotIntro,{refutation->root},{neg}});
            p::Judgment bridge{{p::negate(neg)},j.conclusion};
            auto rup=henpeck::solvers::sat::generate_rup(bridge,b);if(!rup)return {};
            auto id=builder.add({p::Rule::RUP,{},p::certificate_terms(bridge),{},std::move(*rup)});
            id=builder.add({p::Rule::ImpIntro,{id},{p::negate(neg)}});
            id=builder.add({p::Rule::ImpElim,{id,discharged}});
            id=builder.add({p::Rule::Weaken,{id},std::vector<Term>(j.assumptions.begin(),j.assumptions.end())});
            auto cert=p::compact_certificate(t,builder.nodes(),id,j,l);
            if(p::Kernel().check(t,cert,policy,l))return cert;
        }catch(const p::Error&){}
        return {};
    };
}
}
