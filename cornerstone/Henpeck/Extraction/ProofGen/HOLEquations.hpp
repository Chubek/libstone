#pragma once
#include "Synthesis.hpp"
namespace Henpeck::proofgen {
namespace hol_equation_detail {
namespace p=Firestone::proof;
}
struct HOLEquation {
    std::string name;
    std::vector<Firestone::proof::Term> formals;
    Firestone::proof::Term rhs;
};
struct HOLEquationArtifact {
    std::string theory, specification, certificate;
    Program program;
};
namespace hol_equation_detail {
// The theorem must assert this explicitly named function's equation for
// all formal arguments. An existential theorem or an arbitrary theorem
// about the function cannot supply executable code.
inline p::Judgment goal(const p::Theory& theory,const HOLEquation& eq,p::Budget& b) {
    auto constant=theory.constants().find(eq.name);
    p::require(constant!=theory.constants().end(),"undefined HOL target symbol");
    p::bounded(eq.formals.size()<=64,"HOL equation arity limit");
    auto lhs=p::Term::constant(eq.name,constant->second);
    std::set<p::Term> scope;std::set<std::string> names;
    for(const auto& formal:eq.formals) {
        synthesis_detail::g::add_variable(theory,formal,scope,names,b);
        lhs=p::Term::apply(p::Op::Apply,{lhs,formal});
    }
    theory.validate(eq.rhs,b);
    synthesis_detail::g::free_in(eq.rhs,scope,b);
    auto claim=p::Term::apply(p::Op::Equal,{lhs,eq.rhs});
    for(auto formal=eq.formals.rbegin();formal!=eq.formals.rend();++formal)
        claim=p::forall(*formal,claim,b);
    return {{},std::move(claim)};
}
inline std::string specification_wire(const HOLEquation& eq,p::Limits limits) {
    std::string out="HEQ1;";
    p::check_name(eq.name);
    p::bounded(eq.formals.size()<=64,"HOL equation arity limit");
    p::field(out,eq.name);p::wire::num(out,eq.formals.size());
    for(const auto& formal:eq.formals) {
        p::wire::emit_term(out,formal);p::wire::check_size(out,limits);
    }
    p::wire::emit_term(out,eq.rhs);p::wire::check_size(out,limits);return out;
}
inline Program checked_program(const p::Theory& theory,const HOLEquation& eq,std::string_view proof,p::Limits limits) {
    p::bounded(proof.size()<=limits.bytes,"HOL equation certificate byte limit");
    p::Budget b(limits);
    auto expected=goal(theory,eq,b);auto certificate=p::deserialize(proof,limits);
    p::require(certificate.claim==expected,"HOL proof is not the requested universal function equation");
    auto remaining=limits;remaining.steps-=b.used();
    auto checked=p::Kernel().check(theory,certificate,{},remaining);
    if(checked.diagnostic.status!=p::Status::Checked||!checked)
        throw p::Error(checked.diagnostic.message,checked.diagnostic.status);
    b.tick(checked.steps);
    p::require(p::serialize(certificate,limits)==proof,"noncanonical HOL certificate");
    std::vector<Param> params;std::map<p::Term,std::string> formals;
    for(const auto& formal:eq.formals) {
        const auto name="p"+std::to_string(params.size());
        params.push_back({name,synthesis_detail::scalar_type(formal.type())});
        formals.emplace(formal,name);
    }
    const auto body=p::normalize(theory,eq.rhs,b);
    auto expr=synthesis_detail::lower(body,formals,b);
    auto name=synthesis_detail::identifier(eq.name);
    Program program{{},{{name,std::move(params),synthesis_detail::scalar_type(eq.rhs.type()),std::move(expr)}},name};
    verify(program,limits);return program;
}
}
inline HOLEquationArtifact extract_hol_equation(const Firestone::proof::Theory& theory,const HOLEquation& eq,
                                     std::string_view certificate,Limits limits={}) {
    auto program=hol_equation_detail::checked_program(theory,eq,certificate,limits);
    return {Firestone::proof::serialize_theory(theory,limits),hol_equation_detail::specification_wire(eq,limits),
            std::string(certificate),std::move(program)};
}
inline bool replay_hol_equation(const Firestone::proof::Theory& theory,const HOLEquation& eq,
                               const HOLEquationArtifact& artifact,Limits limits={}) {
    try {
        if(artifact.theory!=Firestone::proof::serialize_theory(theory,limits)||
           artifact.specification!=hol_equation_detail::specification_wire(eq,limits))return false;
        return artifact.program==hol_equation_detail::checked_program(theory,eq,artifact.certificate,limits);
    } catch(const Error&){return false;}
      catch(const std::bad_alloc&){return false;}
}
inline std::string serialize_hol_equation(const HOLEquationArtifact& artifact,Limits limits={}) {
    wire_detail::Writer out("HPE1;",limits);
    for(const auto* part:{&artifact.theory,&artifact.specification,&artifact.certificate})out.field(*part);
    return out.take();
}
inline HOLEquationArtifact load_hol_equation(std::string_view wire,const Firestone::proof::Theory& theory,
                                           const HOLEquation& eq,Limits limits={}) {
    namespace p=Firestone::proof;
    p::bounded(wire.size()<=limits.bytes,"HOL equation bundle byte limit");
    p::require(wire.substr(0,5)=="HPE1;","invalid HOL equation bundle");
    p::Budget b(limits);p::wire::Reader reader(wire.substr(5),b);
    const auto tw=reader.str(),spec=reader.str(),cert=reader.str();reader.end();
    p::require(tw==p::serialize_theory(theory,limits)&&spec==hol_equation_detail::specification_wire(eq,limits),
               "HOL equation theory/specification mismatch");
    auto artifact=extract_hol_equation(theory,eq,cert,limits);
    p::require(serialize_hol_equation(artifact,limits)==wire,"noncanonical HOL equation bundle");
    return artifact;
}
}
