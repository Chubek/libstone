#pragma once
#include "IR.hpp"
#include "../../Inductives/Inductive.hpp"
#include "../../Inductives/WellFounded.hpp"

namespace Henpeck::proofgen {

// A trace is explanatory evidence, never authority to erase arbitrary source
// data. Replay recomputes it and the entire program from the original proof.
struct ErasureRecord { std::string reason, source_type; };
inline bool operator==(const ErasureRecord& a,const ErasureRecord& b){
    return a.reason==b.reason&&a.source_type==b.source_type;
}
struct ConstructiveArtifact {
    std::string certificate;
    Program program;
    std::vector<ErasureRecord> erasure;
};

namespace constructive_detail {
namespace dt=Firestone::proof::dtt;
namespace ind=Henpeck::inductive;
using S=dt::Expr;
using K=dt::Kind;

struct Representation { Type type; bool erased=false; };
struct Binding { S type; Representation rep; std::string name; };

// Only representation failures that may disappear by definitional
// specialization use this diagnostic. Kernel and resource errors propagate.
struct NeedsSpecialization : Error {
    using Error::Error;
};

// Only the checked constructive foundation is accepted. All type inference and
// conversion are delegated to that foundation; this cursor just maintains the
// runtime names that survived erasure.
class Lower {
    Budget& budget_;
    const ind::Signature* sig_;
    std::optional<ind::Checker> checker_;
    std::vector<Binding> env_;
    std::size_t next_=0, nodes_=0, trace_bytes_=0;
    Program program_;
    std::vector<ErasureRecord> trace_;
    std::set<std::size_t> declared_;

    void node(std::size_t depth){
        budget_.tick();budget_.depth(depth);
        bounded(++nodes_<=budget_.limits().nodes,"constructive extraction node limit");
    }
    S norm(const S& t){
        return sig_?ind::normalize(*sig_,t,budget_):dt::normalize(t,budget_);
    }
    S infer(const S& t){
        // Re-close the subterm using actual source annotations, not an
        // independently invented type system. The inferred telescope is then
        // opened by inspecting its Pi bodies (which retain de Bruijn indices).
        S wrapped=t;
        for(auto i=env_.rbegin();i!=env_.rend();++i)
            wrapped=dt::lam(i->type,wrapped);
        S ty=checker_?checker_->infer_closed_with_budget(wrapped,budget_):
                       dt::Checker().infer_closed_with_budget(wrapped,budget_);
        for(std::size_t i=0;i<env_.size();++i){
            require(ty.kind()==K::Pi,"inferred binder telescope missing");
            ty=ty.args()[1];
        }
        return norm(ty);
    }
    void erased(const std::string& reason,const S& source){
        const auto n=reason.size()+source.key().size();
        bounded(n<=budget_.limits().bytes-trace_bytes_,"constructive erasure trace limit");
        bounded(trace_.size()<budget_.limits().nodes,"constructive erasure trace count");
        trace_bytes_+=n;trace_.push_back({reason,source.key()});
    }
    std::string fresh(){budget_.tick();return "v"+std::to_string(next_++);}
    Type family_type(std::size_t fid){
        require(sig_&&fid<sig_->families().size(),"inductive representation requires checked signature");
        declare_family(fid);
        return data_type(sig_->families()[fid].name);
    }
    Representation rep(const S& source,std::size_t depth=1){
        node(depth);
        auto t=norm(source);const auto& a=t.args();
        switch(t.kind()){
        case K::Nat:return {nat_type()};
        // A universe denotes types and an identity denotes equality evidence.
        // No arbitrary proposition/type is presumed irrelevant.
        case K::Universe:case K::Id:return {unit_type(),true};
        case K::Pi:{
            auto r=rep(a[1],depth+1);
            if(r.erased)return r;
            auto d=rep(a[0],depth+1);
            if(d.erased)return r;
            return {function_type({d.type},r.type)};
        }
        case K::Sigma:{
            auto x=rep(a[0],depth+1),y=rep(a[1],depth+1);
            if(x.erased)return y;
            if(y.erased)return x;
            return {pair_type(x.type,y.type)};
        }
        case K::Family:return {family_type(t.index())};
        default:throw NeedsSpecialization("unsupported dependent runtime representation (not uniform under open binders)");
        }
    }
    Representation field_rep(const ind::Field& f){
        return rep(ind::field_shape(f));
    }
    void declare_family(std::size_t fid){
        if(!declared_.insert(fid).second)return;
        const auto& f=sig_->families().at(fid);
        Datatype d{f.name,{}};
        for(const auto& c:sig_->constructors()){
            if(c.family!=fid)continue;
            Constructor ctor{c.name,{}};
            for(const auto& field:c.fields){
                auto r=field_rep(field);
                if(r.erased)continue;
                ctor.fields.push_back(r.type);
            }
            d.constructors.push_back(std::move(ctor));
        }
        require(!d.constructors.empty(),"empty inductive family has no runtime representation");
        program_.data.push_back(std::move(d));
    }
    Expr unit()const{return {Op::Unit,unit_type()};}
    Expr apply(Expr f,Expr x){
        require(f.type.kind==Ty::Function&&f.type.args.size()==2&&f.type.args[0]==x.type,
                "dependent function representation is not uniform");
        Type result=f.type.args.back();return {Op::Apply,std::move(result),{}, {std::move(f),std::move(x)}};
    }
    Expr under(const S& type,const Representation& r,const S& body,std::size_t depth,std::string name={}){
        env_.push_back({type,r,std::move(name)});
        auto result=lower(body,depth+1);
        env_.pop_back();return result;
    }
    void check_uniform(const Representation& expected,const S& motive,std::size_t arity){
        // A motive whose output type has a different runtime representation
        // at particular indices cannot be compiled using a single fixed type.
        S x=dt::lift(motive,static_cast<std::ptrdiff_t>(arity),0,budget_);
        for(std::size_t i=0;i<arity;++i)x=dt::app(x,dt::var(arity-i-1));
        try {
            auto r=rep(x);
            require(r.erased==expected.erased&&r.type==expected.type,"nonuniform dependent elimination motive");
        } catch(const NeedsSpecialization&){
            throw Error("nonuniform dependent elimination motive");
        }
    }
    Expr natrec(const S& t,const Representation& result,std::size_t depth){
        const auto& a=t.args();check_uniform(result,a[0],1);
        auto n=lower(a[3],depth+1),base=lower(a[1],depth+1),step=lower(a[2],depth+1);
        auto i=fresh(),r=fresh();
        auto body=apply(apply(std::move(step),variable(i,nat_type())),variable(r,result.type));
        Expr binary{Op::Lambda,function_type({nat_type(),result.type},result.type),{},
                    {std::move(body)},{i,r}};
        return {Op::NatRec,result.type,{}, {std::move(n),std::move(base),std::move(binary)}};
    }
    Expr constructor_expr(const S& t,const Representation& result,std::size_t depth){
        const auto& c=sig_->constructors().at(t.index());
        std::vector<Expr> fields;
        for(std::size_t i=0;i<c.fields.size();++i){
            const auto& f=c.fields[i];auto r=field_rep(f);
            if(r.erased){erased("constructor evidence field",infer(t.args()[i]));continue;}
            auto value=lower(t.args()[i],depth+1);
            require(value.type==r.type,"inductive runtime field mismatch");fields.push_back(std::move(value));
        }
        return {Op::Construct,result.type,c.name,std::move(fields)};
    }
    void collect_families(const S& t,std::set<std::size_t>& families){
        budget_.tick();budget_.depth(t.depth());
        if(t.kind()==K::Family&&families.insert(t.index()).second){
            for(const auto& c:sig_->constructors())if(c.family==t.index())
                for(const auto& f:c.fields)if(!f.ordinary)collect_families(ind::field_shape(f),families);
        }
        // Family indices are Nat, so no additional dependencies live there.
        if(t.kind()!=K::Family)for(const auto& a:t.args())collect_families(a,families);
    }
    Representation motive_rep(const S& motive,std::size_t arity){
        S x=dt::lift(motive,static_cast<std::ptrdiff_t>(arity),0,budget_);
        for(std::size_t i=0;i<arity;++i)x=dt::app(x,dt::var(arity-i-1));
        return rep(x);
    }
    static std::string hypothesis_family(const Type& t,const std::vector<unsigned>& path){
        const Type* at=&t;
        for(auto step:path)at=step<2?&at->args.at(step):&at->args.back();
        require(at->kind==Ty::Data,"invalid runtime hypothesis path");return at->name;
    }
    Expr eliminate(const S& t,const Representation& result,std::size_t depth){
        const auto& a=t.args();const auto fid=t.index();
        const auto& fs=sig_->families();const auto& cs=sig_->constructors();
        check_uniform(result,a[fid],fs[fid].index_count+1);
        std::set<std::size_t> selected;collect_families(ind::family(fid),selected);
        bool grouped=selected.size()>1;
        for(const auto& c:cs)if(selected.count(c.family))for(const auto& f:c.fields)if(f.nested&&ind::hypotheses(f))grouped=true;
        // Preserve the original single-family wire encoding for its original
        // profile, and use grouped folds only when they are required.
        auto subject=lower(a.back(),depth+1);
        FoldResults results;std::set<std::string> erased_families;
        for(auto id:selected){
            auto r=motive_rep(a[id],fs[id].index_count+1);
            auto name=family_type(id).name;results.emplace(name,r.type);
            if(r.erased)erased_families.insert(name);
        }
        std::vector<Expr> kids={std::move(subject)};bool recursive=false;
        for(auto id:selected){
            auto family=fs[id].name;auto r=results.at(family);bool live=!erased_families.count(family);
            std::vector<Expr> branches;
            for(std::size_t cid=0;cid<cs.size();++cid){
                const auto& c=cs[cid];if(c.family!=id)continue;
                auto method=lower(a[fs.size()+cid],depth+1);
                std::vector<std::string> names;std::vector<Type> fields;
                for(const auto& f:c.fields){auto fr=field_rep(f);if(fr.erased)continue;
                    auto n=fresh();names.push_back(n);fields.push_back(fr.type);
                    if(live)method=apply(std::move(method),variable(n,fr.type));}
                for(const auto& f:fields)for(const auto& h:fold_hypotheses(f,results,budget_)){
                    recursive=true;auto n=fresh();names.push_back(n);
                    if(live&&!erased_families.count(hypothesis_family(f,h.path)))method=apply(std::move(method),variable(n,h.type));
                }
                require(method.type==r,"elimination method runtime result mismatch");
                branches.push_back({Op::Branch,r,c.name,{std::move(method)},std::move(names)});
            }
            if(grouped)kids.push_back({Op::Branch,r,family,std::move(branches),{}});
            else kids.insert(kids.end(),std::make_move_iterator(branches.begin()),std::make_move_iterator(branches.end()));
        }
        return {grouped?Op::GroupFold:recursive?Op::Fold:Op::Match,result.type,{},std::move(kids)};
    }
    Expr lower(const S& t,std::size_t depth){
        node(depth);
        const auto& a=t.args();auto ty=infer(t);auto r=rep(ty);
        if(r.erased){erased("type or equality-only computation",ty);return unit();}
        Expr out;
        switch(t.kind()){
        case K::Zero:out=number(Integer(0));break;
        case K::Succ:out=primitive("succ",nat_type(),{lower(a[0],depth+1)});break;
        case K::Var:{
            require(t.index()<env_.size(),"unbound extraction variable");
            const auto& b=env_[env_.size()-t.index()-1];
            require(!b.rep.erased&&b.rep.type==r.type,"erased variable used computationally");out=variable(b.name,r.type);break;
        }
        case K::Lambda:{
            auto d=rep(a[0]);
            if(d.erased){
                erased("irrelevant function binder",a[0]);
                out=under(a[0],d,a[1],depth);
            }else{
                auto name=fresh();auto body=under(a[0],d,a[1],depth,name);
                out={Op::Lambda,r.type,{}, {std::move(body)},{name}};
            }
            break;
        }
        case K::Apply:{
            auto fty=infer(a[0]);require(fty.kind()==K::Pi,"source application is not Pi");
            auto d=rep(fty.args()[0]);auto f=lower(a[0],depth+1);
            if(d.erased){erased("irrelevant application argument",fty.args()[0]);out=std::move(f);}
            else out=apply(std::move(f),lower(a[1],depth+1));
            break;
        }
        case K::Let:{
            auto d=rep(a[0]);
            if(d.erased){erased("irrelevant let binding",a[0]);out=under(a[0],d,a[2],depth);}
            else{
                auto v=lower(a[1],depth+1);auto n=fresh();auto body=under(a[0],d,a[2],depth,n);
                out={Op::Let,r.type,n,{std::move(v),std::move(body)}};
            }
            break;
        }
        case K::Pair:{
            auto s=norm(a[0]);require(s.kind()==K::Sigma,"source pair is not Sigma");
            auto x=rep(s.args()[0]),y=rep(s.args()[1]);
            if(x.erased){erased("irrelevant Sigma first component",s.args()[0]);out=lower(a[2],depth+1);}
            else if(y.erased){erased("irrelevant Sigma second component",s.args()[1]);out=lower(a[1],depth+1);}
            else out={Op::Pair,r.type,{}, {lower(a[1],depth+1),lower(a[2],depth+1)}};
            break;
        }
        case K::First:case K::Second:{
            auto s=infer(a[0]);require(s.kind()==K::Sigma,"source projection is not Sigma");
            auto x=rep(s.args()[0]),y=rep(s.args()[1]);auto p=lower(a[0],depth+1);
            if(x.erased||y.erased)out=std::move(p);
            else out={t.kind()==K::First?Op::First:Op::Second,r.type,{}, {std::move(p)}};
            break;
        }
        case K::NatRec:out=natrec(t,r,depth);break;
        case K::Construct:out=constructor_expr(t,r,depth);break;
        case K::Eliminate:out=eliminate(t,r,depth);break;
        case K::J:{
            // No computational equality transport is silently discarded.
            // Admit only an actual kernel reduction of J to a non-J term.
            auto reduced=norm(t);
            if(reduced.kind()==K::J)
                throw NeedsSpecialization("neutral computational equality transport is unsupported");
            out=lower(reduced,depth+1);break;
        }
        default:throw Error("unsupported computational constructive term");
        }
        require(out.type==r.type,"source-dependent runtime representation mismatch");
        return out;
    }
public:
    Lower(Budget& budget,const ind::Signature* sig=nullptr):budget_(budget),sig_(sig){
        if(sig_)checker_.emplace(*sig_);
    }
    ConstructiveArtifact run(std::string_view proof,const S& term,const S& type){
        auto r=rep(type);auto body=lower(term,1);
        require(body.type==r.type,"checked theorem type and extracted type disagree");
        std::vector<Param> args;
        while(body.type.kind==Ty::Function){
            node(1);
            // Flatten only the closed entry's leading curried telescope.
            // All interior functions retain their exact curried types.
            require(body.type.args.size()==2,"unexpected source function arity");
            if(body.op==Op::Lambda){
                args.push_back({body.names.at(0),body.type.args[0]});
                Expr inside=std::move(body.kids[0]);body=std::move(inside);
            }else{
                auto n=fresh();auto ty=body.type.args[0];args.push_back({n,ty});
                body=apply(std::move(body),variable(n,ty));
            }
        }
        program_.entry="extracted";
        program_.functions.push_back({program_.entry,std::move(args),body.type,std::move(body)});
        verify(program_,budget_.limits());
        return {std::string(proof),std::move(program_),std::move(trace_)};
    }
};

inline ConstructiveArtifact lower_checked(std::string_view proof,const S& term,const S& type,
                                          Budget& budget,const ind::Signature* sig=nullptr){
    try {
        return Lower(budget,sig).run(proof,term,type);
    } catch(const NeedsSpecialization&){
        // A local abstraction or let can hide a redex: e.g. J under an
        // equality binder whose sole application actually supplies Refl.
        // Retry only on an actual kernel reduction of the checked term, in
        // the same theory and budget, with a fresh lowering state. The
        // original checked type still determines the entry representation.
        auto reduced=sig?ind::normalize(*sig,term,budget):dt::normalize(term,budget);
        if(reduced==term)throw;
        return Lower(budget,sig).run(proof,reduced,type);
    }
}

inline void check_lowering(const ConstructiveArtifact& actual,const ConstructiveArtifact& expected){
    require(actual.program==expected.program&&actual.erasure==expected.erasure,
            "constructive artifact replay failed");
}

inline void count_source_nodes(const S& term,std::size_t depth,std::size_t& remaining,Budget& budget){
    budget.tick();budget.depth(depth);
    bounded(remaining>0,"source application node limit");--remaining;
    for(const auto& child:term.args())count_source_nodes(child,depth+1,remaining,budget);
}

inline std::string application_certificate(const dt::CheckedTerm& application,Limits limits){
    return dt::serialize(application.term(),application.type(),limits);
}
inline std::string application_certificate(const ind::CheckedTerm& application,Limits limits){
    return ind::serialize(application,limits);
}

template<class Checker,class Checked>
ConstructiveArtifact apply_checked(const Checker& checker,const Checked& original,std::size_t proof_bytes,
                                   const std::vector<S>& arguments,Budget& budget,
                                   const ind::Signature* sig=nullptr){
    auto term=original.term();
    auto type=original.type();
    bounded(proof_bytes<=budget.limits().bytes,"source certificate exceeds byte limit");
    auto remaining_bytes=budget.limits().bytes-proof_bytes;
    auto remaining_nodes=budget.limits().nodes;
    count_source_nodes(term,1,remaining_nodes,budget);
    for(const auto& argument:arguments){
        bounded(argument.key().size()<=remaining_bytes,"source arguments exceed byte limit");
        remaining_bytes-=argument.key().size();
        bounded(remaining_nodes>0,"source application node limit");--remaining_nodes; // Apply node
        count_source_nodes(argument,1,remaining_nodes,budget);

        auto pi=sig?ind::normalize(*sig,type,budget):dt::normalize(type,budget);
        require(pi.kind()==K::Pi,"too many source arguments");
        // Check the exact argument as a closed term, even if its entire
        // representation will later be erased.
        const auto checked_argument=checker.check_with_budget(argument,pi.args()[0],budget);
        if(!checked_argument)throw Error(checked_argument.diagnostic.message,checked_argument.diagnostic.status);
        budget.depth(std::max(term.depth(),argument.depth())+1);
        term=dt::app(term,argument);
        type=dt::subst(pi.args()[1],argument,0,budget);
    }

    count_source_nodes(type,1,remaining_nodes,budget);
    const auto application=checker.check_with_budget(term,type,budget);
    if(!application)throw Error(application.diagnostic.message,application.diagnostic.status);
    const auto evidence=application_certificate(*application.checked,budget.limits());
    return lower_checked(evidence,application.checked->term(),application.checked->type(),budget,sig);
}

inline ConstructiveArtifact apply_source(const dt::Result& original,std::size_t proof_bytes,
                                         const std::vector<S>& arguments,Budget& budget){
    if(!original)throw Error(original.diagnostic.message,original.diagnostic.status);
    return apply_checked(dt::Checker(),*original.checked,proof_bytes,arguments,budget);
}
inline ConstructiveArtifact apply_source(const ind::Result& original,std::size_t proof_bytes,
                                         const std::vector<S>& arguments,Budget& budget){
    if(!original)throw Error(original.diagnostic.message,original.diagnostic.status);
    const auto& sig=original.checked->signature();
    return apply_checked(ind::Checker(sig),*original.checked,proof_bytes,arguments,budget,&sig);
}
}

inline ConstructiveArtifact extract_constructive(std::string_view proof,Limits limits={}){
    namespace cd=constructive_detail;
    Budget b(limits);
    if(proof.substr(0,5)=="FSD1;"){
        const auto checked=cd::dt::check_serialized_with_budget(proof,b);
        if(!checked)throw Error(checked.diagnostic.message,checked.diagnostic.status);
        return cd::lower_checked(proof,checked.checked->term(),checked.checked->type(),b);
    }
    if(proof.substr(0,5)=="FHI1;"){
        const auto checked=cd::ind::check_serialized_with_budget(proof,b);
        if(!checked)throw Error(checked.diagnostic.message,checked.diagnostic.status);
        return cd::lower_checked(proof,checked.checked->term(),checked.checked->type(),b,&checked.checked->signature());
    }
    throw Error("constructive extraction requires independently checked FSD1 or FHI1 evidence");
}
// Pin the caller's expected FHI1 theory; the self-contained signature in
// a certificate is not a substitute for application-level signature identity.
inline ConstructiveArtifact extract_constructive_for(const Henpeck::inductive::Signature& expected,
                                                        std::string_view proof,Limits limits={}){
    Budget b(limits);
    auto checked=constructive_detail::ind::check_serialized_for_with_budget(expected,proof,b);
    if(!checked)throw Error(checked.diagnostic.message,checked.diagnostic.status);
    return constructive_detail::lower_checked(proof,checked.checked->term(),checked.checked->type(),b,&checked.checked->signature());
}

// Specialize the exact supplied FSD1/FHI1 certificate by a prefix of its
// source arguments, including any erased Pi binders. Each argument must be a
// closed term in that foundation. Use apply_constructive_for when the
// FHI1 theory is independently pinned.
//
// The returned certificate checks the newly constructed closed application;
// it is independently replayable and is not evidence that an already emitted
// program for the original certificate was run. Any unapplied runtime
// parameters retain the ordinary IR input contract.
inline ConstructiveArtifact apply_constructive(std::string_view original_certificate,
    const std::vector<Firestone::proof::dtt::Expr>& arguments,Limits limits={}){
    namespace cd=constructive_detail;
    Budget budget(limits);
    if(original_certificate.substr(0,5)=="FSD1;"){
        const auto original=cd::dt::check_serialized_with_budget(original_certificate,budget);
        return cd::apply_source(original,original_certificate.size(),arguments,budget);
    }
    if(original_certificate.substr(0,5)=="FHI1;"){
        const auto original=cd::ind::check_serialized_with_budget(original_certificate,budget);
        return cd::apply_source(original,original_certificate.size(),arguments,budget);
    }
    throw Error("source application requires independently checked FSD1 or FHI1 evidence");
}

inline ConstructiveArtifact apply_constructive_for(const Henpeck::inductive::Signature& expected,
    std::string_view original_certificate,const std::vector<Firestone::proof::dtt::Expr>& arguments,Limits limits={}){
    Budget budget(limits);
    const auto original=constructive_detail::ind::check_serialized_for_with_budget(expected,original_certificate,budget);
    return constructive_detail::apply_source(original,original_certificate.size(),arguments,budget);
}

inline bool replay_constructive(const ConstructiveArtifact& artifact,Limits limits={}){
    try{
        constructive_detail::check_lowering(artifact,extract_constructive(artifact.certificate,limits));
        return true;
    }catch(const std::exception&){return false;}
}
inline bool replay_constructive(std::string_view expected,const ConstructiveArtifact& artifact,Limits limits={}){
    return expected==artifact.certificate&&replay_constructive(artifact,limits);
}
inline bool replay_constructive(const Henpeck::inductive::Signature& expected,
                                const ConstructiveArtifact& artifact,Limits limits={}){
    try{
        constructive_detail::check_lowering(artifact,extract_constructive_for(expected,artifact.certificate,limits));
        return true;
    }catch(const std::exception&){return false;}
}
}

#include "ConstructiveWire.hpp"
