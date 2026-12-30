#pragma once
#include "../symbolic-exec/Constraint.hpp"
#include <libproof/LibProof.hpp>
namespace wetstone::proof::henpeck {
namespace lp=Firestone::proof;
struct Obligation {symbolic::PathCondition premises;symbolic::Expr conclusion;};
struct Artifact {std::string theory,certificate;};
// Translate mathematical Int and Bool expressions to the same checked HOL
// kernel used by Henpeck. Unsupported operations are rejected (in particular
// C truncating division/modulo and fixed-width overflow are not Int HOL).
class Translator {
    lp::Budget budget_;
    std::map<std::string,symbolic::Sort> variables_;
    static std::string name(const std::string& n){
        if(n.empty()||n.size()>120)throw std::invalid_argument("unsupported proof variable name");
        std::string r="wet_";const char* hex="0123456789abcdef";
        for(unsigned char c:n){r+=hex[c>>4];r+=hex[c&15];}return r;
    }
    lp::Term term(const symbolic::Expr& e,std::size_t depth=0){
        using K=symbolic::Kind;using O=lp::Op;
        budget_.tick();budget_.depth(depth);
        switch(e.kind){
        case K::Integer:if(e.sort!=symbolic::Sort::Integer||e.lhs||e.rhs)throw std::invalid_argument("invalid integer leaf");return lp::integer(e.literal);
        case K::Boolean:if(e.sort!=symbolic::Sort::Boolean||e.lhs||e.rhs||e.literal<0||e.literal>1)throw std::invalid_argument("invalid Boolean leaf");return lp::Term::truth(e.literal!=0);
        case K::Variable:{
            if(e.lhs||e.rhs)throw std::invalid_argument("invalid variable leaf");
            auto [it,inserted]=variables_.emplace(e.symbol,e.sort);
            if(!inserted&&it->second!=e.sort)throw std::invalid_argument("inconsistent proof variable sort");
            return lp::Term::free(name(e.symbol),e.sort==symbolic::Sort::Boolean?lp::Type::boolean():lp::Type::integer());
        }
        case K::Neg: case K::Not:{
            if(!e.lhs||e.rhs||e.sort!=(e.kind==K::Neg?symbolic::Sort::Integer:symbolic::Sort::Boolean))throw std::invalid_argument("malformed unary proof expression");
            return lp::unary(e.kind==K::Neg?O::Neg:O::Not,term(*e.lhs,depth+1));
        }
        default:break;
        }
        if(!e.lhs||!e.rhs)throw std::invalid_argument("malformed binary proof expression");
        auto arithmetic=e.kind==K::Add||e.kind==K::Sub||e.kind==K::Mul;
        if(e.sort!=(arithmetic?symbolic::Sort::Integer:symbolic::Sort::Boolean))throw std::invalid_argument("malformed binary proof sort");
        auto a=term(*e.lhs,depth+1),b=term(*e.rhs,depth+1);
        switch(e.kind){
        case K::Add:return lp::binary(O::Add,a,b);
        case K::Sub:return lp::binary(O::Sub,a,b);
        case K::Mul:return lp::binary(O::Mul,a,b);
        case K::Eq:return lp::equal(a,b);
        case K::Ne:return lp::negate(lp::equal(a,b));
        case K::Lt:return lp::binary(O::Lt,a,b);
        case K::Le:return lp::binary(O::Le,a,b);
        case K::Gt:return lp::binary(O::Lt,b,a);
        case K::Ge:return lp::binary(O::Le,b,a);
        case K::And:return lp::conjunction(a,b);
        case K::Or:return lp::disjunction(a,b);
        default:throw std::invalid_argument("unsupported proof expression");
        }
    }
public:
    explicit Translator(lp::Limits limits):budget_(limits){}
    lp::Judgment judgment(const Obligation& obligation){
        lp::Judgment j{{},term(obligation.conclusion)};
        for(const auto& e:obligation.premises)j.assumptions.insert(term(e));
        return j;
    }
};
inline std::optional<Artifact> certify_judgment(const lp::Judgment& claim,lp::Limits limits={}){
    try{
        lp::Theory theory;
        // No axioms or trusted external certificates are inserted.
        std::optional<lp::Certificate> cert;
        for(auto tactic:{lp::linarith(),lp::auto_tactic(),lp::finite_tactic()}){
            try {cert=lp::run_tactic(tactic,theory,claim,{},limits);if(cert)break;}
            catch(const lp::Error& e){if(e.status()==lp::Status::ResourceLimit)return {};}
        }
        if(!cert)return {};
        auto check=lp::Kernel().check(theory,*cert,{},limits);
        if(!check||check.diagnostic.status!=lp::Status::Checked)return {};
        return Artifact{lp::serialize_theory(theory,limits),lp::serialize(*cert,limits)};
    }catch(const lp::Error&){return {};}catch(const std::invalid_argument&){return {};}
}
inline std::optional<Artifact> certify(const Obligation& obligation,lp::Limits limits={}){
    try{return certify_judgment(Translator(limits).judgment(obligation),limits);}
    catch(const lp::Error&){return {};}catch(const std::invalid_argument&){return {};}
}
inline bool replay_judgment(const lp::Judgment& claim,const Artifact& artifact,lp::Limits limits={}){
    try{
        lp::Theory theory;
        if(artifact.theory!=lp::serialize_theory(theory,limits))return false;
        auto cert=lp::deserialize(artifact.certificate,limits);
        if(cert.claim!=claim||lp::serialize(cert,limits)!=artifact.certificate)return false;
        auto result=lp::Kernel().check(theory,cert,{},limits);
        return result&&result.diagnostic.status==lp::Status::Checked;
    }catch(const lp::Error&){return false;}catch(const std::invalid_argument&){return false;}
}
inline bool replay(const Obligation& obligation,const Artifact& artifact,lp::Limits limits={}){
    try{return replay_judgment(Translator(limits).judgment(obligation),artifact,limits);}
    catch(const lp::Error&){return false;}catch(const std::invalid_argument&){return false;}
}
}
