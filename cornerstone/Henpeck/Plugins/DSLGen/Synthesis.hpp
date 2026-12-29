#pragma once
#include "DSLGen.hpp"

namespace henpeck::plugins {
// A constructor can be recovered from an already checked definitional
// equality. The candidate RHS is taken from the proof's exact judgment, not
// guessed from a theorem name or presentation. Only an authenticated,
// computationally supported closed lambda is extractable in this HOL profile.
inline Constructor from_definition(const Language& language,Constructor signature,const p::Theory& theory,
                                   const Law& law,p::Policy policy={},p::Limits limits={}){
    p::require(law.goal==law.proof.claim&&law.goal.assumptions.empty(),"extraction requires unconditional exact claim");
    auto result=p::Kernel().check(theory,law.proof,policy,limits);
    if(!result)throw p::Error(result.diagnostic.message,result.diagnostic.status);
    const auto& eq=result.theorem->judgment().conclusion;
    p::require(eq.op()==p::Op::Equal,"definition extraction requires equality");
    auto symbol=constructor_symbol(language,signature);
    auto it=theory.definitions().find(symbol);
    p::require(it!=theory.definitions().end(),"definition must be declared in checked theory");
    auto lhs=p::Term::constant(symbol,it->second.type());
    p::require(eq.args()[0]==lhs&&eq.args()[1]==it->second,"not the exact constructor definition");
    auto denotation=[&](const std::string& sort){
        if(scalar(sort))return scalar_type(sort);
        for(const auto& t:language.sorts)if(t.name==sort)return t.denotation;
        throw p::Error("unknown constructor extraction sort");
    };
    p::Budget budget(limits);
    std::set<p::Term> vars;
    auto rhs=eq.args()[1];
    for(const auto& field:signature.fields){
        auto var=p::Term::free(field.name,denotation(field.sort));
        p::require(rhs.op()==p::Op::Lambda&&rhs.binder_type()==var.type()&&vars.insert(var).second,
                   "definition lambda/field mismatch");
        rhs=p::instantiate(rhs,var,budget);
    }
    p::require(rhs.type()==denotation(signature.result),"definition result sort mismatch");
    validate_semantics(rhs,vars,budget);
    signature.semantics=rhs;
    return signature;
}

struct SynthesisRequest {
    // Constructor name, result and fields form a signature; semantics is
    // replaced by the search candidate. Skeleton must not contain this name.
    Constructor signature;
    p::Term result;             // fresh result metavariable (ordinary free term)
    p::Term ensures;            // Boolean formula over result and field values
    std::vector<p::Term> seeds; // scalar literals/expressions; fields are implicit seeds
    std::vector<p::Op> operators;
    std::size_t max_depth=3, max_candidates=512, max_attempts=4096;
};
struct SynthesisResult {
    std::optional<CompiledLanguage> model;
    std::optional<Law> law;
    std::size_t tried=0, constructed=0, attempts=0;
    p::Status status=p::Status::Unknown;
};
// Typed bounded enumeration with per-candidate theorem replay. A solver is a
// trusted host computation (not sandboxed), but its certificate is untrusted.
// No assumption of completeness, optimality or general constructive extraction.
inline SynthesisResult synthesize(const Language& skeleton,const SynthesisRequest& req,
                                  const p::Theory& base=p::Theory{},
                                  const p::Tactic& prover=p::auto_tactic(),
                                  p::Policy policy={},p::Limits limits={}){
    p::bounded(req.max_depth>0&&req.max_depth<=6&&req.max_candidates>0&&req.max_candidates<=4096&&
               req.max_attempts>0&&req.max_attempts<=65536,"synthesis search limits");
    p::require(bool(prover),"missing synthesis prover");
    p::bounded(req.seeds.size()<=req.max_candidates&&req.operators.size()<=64,"synthesis grammar bounds");
    auto denotation=[&](const std::string& sort){
        if(scalar(sort))return scalar_type(sort);
        for(const auto& s:skeleton.sorts)if(s.name==sort)return s.denotation;
        throw p::Error("unknown synthesis sort");
    };
    auto result_type=denotation(req.signature.result);
    p::require(req.result.op()==p::Op::Free&&!req.result.contains_local()&&req.result.type()==result_type,
               "bad synthesis result variable");
    std::vector<p::Term> fields;
    std::set<p::Term> vars;
    for(const auto& f:req.signature.fields){
        auto term=p::Term::free(f.name,denotation(f.sort));
        p::require(term!=req.result&&vars.insert(term).second,"duplicate synthesis variable");
        fields.push_back(term);
    }
    p::Budget validation(limits);
    base.proposition(req.ensures,validation);
    auto allowed=vars;
    allowed.insert(req.result);
    std::set<p::Term> free;
    p::collect_free(req.ensures,free,validation);
    for(const auto& v:free)p::require(allowed.count(v),"unbound postcondition variable");
    p::require(free.count(req.result),"postcondition must constrain result variable");
    for(auto op:req.operators)(void)semantic_op(op);
    // Validate the completed signature before searching. A dummy literal
    // does not become an admitted definition outside this local trial.
    auto candidate_language=[&](const p::Term& body){
        Language l=skeleton;
        auto c=req.signature;
        c.semantics=body;
        l.constructors.push_back(std::move(c));
        return CompiledLanguage(std::move(l),base,limits);
    };
    (void)candidate_language(result_type.kind()==p::Sort::Bool?p::Term::truth(false):p::Term::number(p::Integer(0),result_type));
    SynthesisResult out;
    std::vector<p::Term> terms;
    std::set<p::Term> seen;
    auto add=[&](const p::Term& term){
        if(terms.size()>=req.max_candidates||seen.count(term)||term.depth()>req.max_depth)return false;
        validate_semantics(term,vars,validation);
        seen.insert(term);
        terms.push_back(term);
        ++out.constructed;
        if(term.type()!=result_type)return false;
        ++out.tried;
        auto model=candidate_language(term);
        auto symbol=constructor_symbol(model.language(),req.signature);
        auto call=p::Term::constant(symbol,model.theory().definitions().at(symbol).type());
        for(const auto& f:fields)call=p::binary(p::Op::Apply,call,f);
        p::Budget b(limits);
        p::Judgment goal{{},p::substitute(req.ensures,{{req.result,call}},b)};
        // Exact goal replay is repeated by CompiledLanguage::check. The
        // result is an open HOL judgment over arbitrary typed field values.
        auto cert=p::run_tactic(prover,model.theory(),goal,policy,limits);
        if(!cert)return false;
        Law law{"synthesized",goal,std::move(*cert)};
        auto theorem=model.check(law,policy);
        out.status=theorem.status();
        out.model.emplace(std::move(model));
        out.law.emplace(std::move(law));
        return true;
    };
    for(const auto& f:fields)if(add(f))return out;
    for(const auto& seed:req.seeds)if(add(seed))return out;
    // Layer by layer; no reference into terms survives a vector append.
    for(std::size_t depth=2;depth<=req.max_depth;++depth){
        const auto count=terms.size();
        for(auto op:req.operators){
            bool unary=op==p::Op::Not||op==p::Op::Neg||op==p::Op::Succ;
            for(std::size_t i=0;i<count;++i){
                for(std::size_t j=0;j<(unary?1:count);++j){
                    if(out.attempts>=req.max_attempts||terms.size()>=req.max_candidates){
                        out.status=p::Status::ResourceLimit;return out;
                    }
                    ++out.attempts;
                    std::optional<p::Term> t;
                    try{
                        t=unary?p::unary(op,terms[i]):p::binary(op,terms[i],terms[j]);
                    }catch(const p::Error& e){
                        // Only an ill-typed grammar production is skipped.
                        if(e.status()!=p::Status::Error)throw;
                    }
                    if(t&&t->depth()==depth&&add(*t))return out;
                }
            }
        }
        if(terms.size()==count)break;
    }
    return out;
}
} // namespace henpeck::plugins
