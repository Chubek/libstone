#pragma once
#include "IR.hpp"
#include "../../Algorithms/EGraph/EGraph.hpp"
#include "../../Algorithms/Synthesis/GeneralWire.hpp"
#include "../../Algorithms/Synthesis/JointSygus.hpp"

namespace Henpeck::proofgen {
namespace synthesis_detail {
namespace p = Firestone::proof;
namespace g = henpeck::algorithms::synthesis::general;

inline Type scalar_type(const p::Type& type) {
    switch (type.kind()) {
    case p::Sort::Bool: return {Ty::Bool, {}, {}};
    case p::Sort::Int: return {Ty::Int, {}, {}};
    case p::Sort::Nat: return {Ty::Nat, {}, {}};
    case p::Sort::BitVector:
        if (type.width() == 64) return {Ty::BV64, {}, {}};
        break;
    default: break;
    }
    throw p::Error("HOL candidate has no executable scalar representation", p::Status::Unknown);
}
inline std::string identifier(const std::string& name) {
    // All byte values have injective encodings. Preserve ordinary identifiers
    // except the reserved escape prefix; backend names are independently mangled.
    const std::string prefix = "hp_x_";
    bool valid = !name.empty() && name.compare(0, prefix.size(), prefix) != 0;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const auto c = name[i];
        valid = valid && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          c == '_' || (i != 0 && c >= '0' && c <= '9'));
    }
    if (valid) return name;
    std::string out = prefix;
    const char* hex = "0123456789abcdef";
    for (unsigned char c : name) {
        out += hex[c >> 4]; out += hex[c & 15];
    }
    return out;
}
inline Expr lower(const p::Term& term, const std::map<p::Term,std::string>& formals, p::Budget& b,
                  std::size_t depth=1) {
    b.tick(); b.depth(depth);
    const auto type = scalar_type(term.type());
    using H = p::Op;
    if (term.op() == H::Free) {
        auto i = formals.find(term);
        p::require(i != formals.end(), "unbound candidate formal");
        return {Op::Var, type, i->second, {}, {}};
    }
    if (term.op() == H::True || term.op() == H::False)
        return {Op::Bool, type, term.op() == H::True ? "true" : "false", {}, {}};
    if (term.op() == H::Number) return {Op::Number, type, term.symbol(), {}, {}};
    std::string op;
    switch (term.op()) {
    case H::Add: op = "add"; break;
    case H::Sub: op = "sub"; break;
    case H::Mul: op = "mul"; break;
    case H::Neg: op = "neg"; break;
    case H::Succ: op = "succ"; break;
    case H::Equal: op = "eq"; break;
    case H::Lt: case H::BvUlt: op = "lt"; break;
    case H::Le: case H::BvUle: op = "le"; break;
    case H::And: op = "and"; break;
    case H::Or: op = "or"; break;
    case H::Not: op = "not"; break;
    case H::BvAnd: op = "bitand"; break;
    case H::BvOr: op = "bitor"; break;
    case H::BvXor: op = "xor"; break;
    case H::BvShl: op = "shl"; break;
    case H::BvLShr: op = "shr"; break;
    case H::Imp: op = "or"; break;
    case H::BvNot: op = "xor"; break;
    default: throw p::Error("HOL candidate uses non-executable operator", p::Status::Unknown);
    }
    std::vector<Expr> args;
    for (const auto& a : term.args()) args.push_back(lower(a, formals, b, depth+1));
    if (term.op() == H::Imp) {
        std::vector<Expr> premise;
        premise.push_back(std::move(args[0]));
        args[0] = primitive("not",type,std::move(premise));
    }
    if (term.op() == H::BvNot)
        args.push_back({Op::Number,type,"18446744073709551615",{},{}});
    return {Op::Prim,type,std::move(op),std::move(args),{}};
}
inline Program lower_program(const g::Plan& plan,const g::Candidate& candidate,p::Limits limits) {
    p::Budget b(limits);
    p::require(candidate.size()==plan.domain().targets.size(),"candidate target count mismatch");
    Program out;
    for (std::size_t i=0; i<candidate.size(); ++i) {
        const auto& target=plan.domain().targets[i];
        std::vector<Param> params;
        std::map<p::Term,std::string> formals;
        for (const auto& formal:target.formals) {
            b.tick();
            const auto name="p"+std::to_string(params.size());
            formals.emplace(formal,name);
            params.push_back({name,scalar_type(formal.type())});
        }
        auto normalized=p::normalize(plan.theory(),candidate[i],b);
        auto body=lower(normalized,formals,b);
        out.functions.push_back({identifier(target.name),std::move(params),scalar_type(candidate[i].type()),std::move(body)});
    }
    p::require(!out.functions.empty(),"empty executable synthesis");
    out.entry=out.functions.front().name;
    verify(out,limits);
    return out;
}
inline std::string problem_wire(const g::Problem& problem,p::Limits limits) {
    std::string out="HPQ1;";
    p::bounded(problem.inputs.size()<=64&&problem.calls.size()<=256&&
               problem.specification.assumptions.size()<=limits.nodes,"synthesis problem size limit");
    p::wire::num(out,problem.inputs.size());
    auto emit=[&](const p::Term& x) {
        p::wire::emit_term(out,x);
        p::wire::check_size(out,limits);
    };
    for (const auto& x:problem.inputs) emit(x);
    p::wire::num(out,problem.calls.size());
    for (const auto& c:problem.calls) {
        p::bounded(c.arguments.size()<=64,"synthesis call arity limit");
        p::wire::num(out,c.target); emit(c.result);
        p::wire::num(out,c.arguments.size());
        for (const auto& arg:c.arguments) emit(arg);
    }
    p::wire::num(out,problem.specification.assumptions.size());
    for (const auto& assumption:problem.specification.assumptions) emit(assumption);
    emit(problem.specification.conclusion);
    return out;
}
inline std::string cost_wire(const g::Cost& cost,p::Limits limits) {
    std::string out="HPC1;";
    p::wire::num(out,cost.default_weight);
    p::wire::num(out,cost.weights.size());
    for (const auto& w:cost.weights) {
        p::require(static_cast<unsigned>(w.first)<=static_cast<unsigned>(p::Op::BvUle),"invalid synthesis cost opcode");
        p::wire::num(out,static_cast<unsigned>(w.first)); p::wire::num(out,w.second);
    }
    p::wire::num(out,cost.constants.size());
    for (const auto& c:cost.constants) {
        p::check_name(c.first); p::field(out,c.first); p::wire::num(out,c.second);
        p::wire::check_size(out,limits);
    }
    p::wire::check_size(out,limits);
    return out;
}
}
using SynthesisCost = synthesis_detail::g::Cost;
using SynthesisStrategy = synthesis_detail::g::Strategy;
struct SynthesisArtifact {
    std::string source;
    std::size_t height=0;
    std::string plan, problem, cost, evidence;
    Program program;
};
struct BoundedSynthesisExhaustion {
    std::size_t height;
    std::string plan, problem, cost, evidence;
};
struct SynthesisOutcome {
    synthesis_detail::p::Diagnostic diagnostic;
    std::optional<SynthesisArtifact> artifact;
    // HGE1 refutations covering the exact elaborated query and bounded grammar.
    std::optional<BoundedSynthesisExhaustion> bounded_exhaustion{};
};
namespace synthesis_detail {
inline Program checked_program(const g::Plan& plan,const g::Problem& problem,const g::Cost& cost,
                                std::string_view evidence,p::Limits limits) {
    // No executable output from classical existence or an axiom-dependent
    // theorem. The evidence includes *a concrete candidate tuple*, checked
    // against the exact externally supplied grammar and instantiated goal.
    p::bounded(plan.height()<=limits.depth,"synthesis plan height limit");
    auto decoded=g::deserialize_evidence(evidence,limits);
    auto verdict=g::replay(plan,problem,cost,decoded,{},limits);
    if(verdict.status!=p::Status::Checked) throw p::Error(verdict.message,verdict.status);
    if(!decoded.candidate) throw p::Error("bounded grammar infeasible; no executable candidate",p::Status::Unknown);
    return lower_program(plan,*decoded.candidate,limits);
}
}
// Strategy callbacks can propose candidates, valuations, or FSP1 proofs.
// The general engine verifies proposals, and replay uses none of the callbacks.
inline SynthesisOutcome synthesize_general_with_strategy(const synthesis_detail::g::Plan& plan,
                                                        const synthesis_detail::g::Problem& problem,
                                                        const SynthesisStrategy& strategy,
                                                        const SynthesisCost& cost={},Limits limits={}) {
    namespace p=synthesis_detail::p; namespace g=synthesis_detail::g;
    try {
        p::bounded(plan.height()<=limits.depth,"synthesis plan height limit");
        auto problem_text=synthesis_detail::problem_wire(problem,limits);
        auto cost_text=synthesis_detail::cost_wire(cost,limits);
        auto result=g::solve(plan,problem,cost,strategy,{},limits);
        if (result.evidence.infeasible) {
            auto evidence=g::serialize_evidence(result.evidence,limits);
            return {{p::Status::Unknown,"checked bounded grammar infeasibility; no executable candidate",{}},
                    {},BoundedSynthesisExhaustion{plan.height(),g::serialize_plan(plan,limits),std::move(problem_text),
                                                  std::move(cost_text),std::move(evidence)}};
        }
        if (!result.evidence.candidate) return {result.diagnostic,{}};
        auto evidence=g::serialize_evidence(result.evidence,limits);
        auto program=synthesis_detail::checked_program(plan,problem,cost,evidence,limits);
        return {{p::Status::Checked,"candidate checked and lowered",{}}, SynthesisArtifact{
            {},plan.height(),g::serialize_plan(plan,limits),std::move(problem_text),
            std::move(cost_text),std::move(evidence),std::move(program)}};
    } catch (const p::Error& e) {return {{e.status(),e.what(),{}},{}};}
      catch (const std::bad_alloc&) {return {{p::Status::ResourceLimit,"allocation failure",{}},{}};}
      catch (const std::exception& e) {return {{p::Status::Error,e.what(),{}},{}};}
}
inline SynthesisOutcome synthesize_general(const synthesis_detail::g::Plan& plan,
                                           const synthesis_detail::g::Problem& problem,
                                           const SynthesisCost& cost={},Limits limits={}) {
    try {
        SynthesisStrategy strategy;
        strategy.verifiers.push_back(henpeck::algorithms::rewriting::tactic());
        strategy.verifiers.push_back(henpeck::algorithms::egraph::tactic());
        return synthesize_general_with_strategy(plan,problem,strategy,cost,limits);
    } catch (const std::bad_alloc&) {return {{Status::ResourceLimit,"allocation failure",{}},{}};}
}
inline Firestone::proof::Diagnostic replay_bounded_exhaustion(const synthesis_detail::g::Plan& plan,
                                                              const synthesis_detail::g::Problem& problem,
                                                              const BoundedSynthesisExhaustion& exhaustion,
                                                              const SynthesisCost& cost={},Limits limits={}) {
    namespace p=synthesis_detail::p; namespace g=synthesis_detail::g;
    try {
        p::bounded(plan.height()<=limits.depth,"synthesis plan height limit");
        p::require(exhaustion.height==plan.height()&&exhaustion.plan==g::serialize_plan(plan,limits)&&
                   exhaustion.problem==synthesis_detail::problem_wire(problem,limits)&&
                   exhaustion.cost==synthesis_detail::cost_wire(cost,limits),"bounded exhaustion plan/problem/cost mismatch");
        auto decoded=g::deserialize_evidence(exhaustion.evidence,limits);
        p::require(decoded.infeasible,"expected bounded exhaustion evidence");
        return g::replay(plan,problem,cost,decoded,{},limits);
    } catch (const p::Error& e) {return {e.status(),e.what(),{}};}
      catch (const std::bad_alloc&) {return {p::Status::ResourceLimit,"allocation failure",{}};}
}
inline SynthesisOutcome synthesize_joint(std::string_view source,std::size_t height,
                                        const SynthesisCost& cost,synthesis_detail::p::Limits limits={}) {
    namespace p=synthesis_detail::p; namespace g=synthesis_detail::g;
    try {
        auto joint=g::parse_joint_sygus(source,limits);
        g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
        auto out=synthesize_general(plan,joint.problem,cost,limits);
        if (out.artifact) out.artifact->source=std::string(source);
        return out;
    } catch (const p::Error& e) {return {{e.status(),e.what(),{}},{}};}
      catch (const std::bad_alloc&) {return {{p::Status::ResourceLimit,"allocation failure",{}},{}};}
}
inline SynthesisOutcome synthesize_joint(std::string_view source,std::size_t height,
                                        synthesis_detail::p::Limits limits={}) {
    return synthesize_joint(source,height,SynthesisCost{},limits);
}
namespace synthesis_detail {
inline Program load_program(const SynthesisArtifact& a,const g::Plan& plan,const g::Problem& problem,
                            const g::Cost& cost,p::Limits limits) {
    p::require(a.height==plan.height()&&a.plan==g::serialize_plan(plan,limits)&&a.problem==problem_wire(problem,limits)&&
               a.cost==cost_wire(cost,limits),"synthesis plan/problem/cost mismatch");
    return checked_program(plan,problem,cost,a.evidence,limits);
}
}
inline bool replay_general(const synthesis_detail::g::Plan& plan,const synthesis_detail::g::Problem& problem,
                           const SynthesisArtifact& artifact,const SynthesisCost& cost={},Limits limits={}) {
    try {
        return artifact.source.empty()&&synthesis_detail::load_program(artifact,plan,problem,cost,limits)==artifact.program;
    } catch (const Error&) {return false;}
      catch (const std::bad_alloc&) {return false;}
}
inline bool replay_synthesis(std::string_view source,std::size_t height,const SynthesisArtifact& artifact,
                             const SynthesisCost& cost,synthesis_detail::p::Limits limits={}) {
    namespace g=synthesis_detail::g; namespace p=synthesis_detail::p;
    try {
        if (source!=artifact.source || height!=artifact.height) return false;
        auto joint=g::parse_joint_sygus(source,limits);
        g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
        return synthesis_detail::load_program(artifact,plan,joint.problem,cost,limits)==artifact.program;
    } catch (const p::Error&) {return false;}
      catch (const std::bad_alloc&) {return false;}
}
inline bool replay_synthesis(std::string_view source,std::size_t height,const SynthesisArtifact& artifact,
                             synthesis_detail::p::Limits limits={}) {
    return replay_synthesis(source,height,artifact,SynthesisCost{},limits);
}
// Portable evidence bundle. Its executable IR is deliberately not trusted
// from the wire: loading always reconstructs the candidate and compares
// against the caller's source/plan/problem/objective. The source constraints,
// including assumptions, are the scope of the proof, not a guarantee of
// correctness for inputs outside those assumptions.
inline std::string serialize_synthesis(const SynthesisArtifact& artifact,synthesis_detail::p::Limits limits={}) {
    namespace p=synthesis_detail::p;
    wire_detail::Writer writer("HPY1;",limits);
    for (const auto* field:{&artifact.source,&artifact.plan,&artifact.problem,&artifact.cost,&artifact.evidence})
        writer.field(*field);
    auto out=writer.take();
    p::wire::num(out,artifact.height); p::wire::check_size(out,limits);
    return out;
}
namespace synthesis_detail {
inline SynthesisArtifact read_bundle(std::string_view wire,p::Limits limits) {
    p::bounded(wire.size()<=limits.bytes,"synthesis bundle byte limit");
    p::require(wire.substr(0,5)=="HPY1;","invalid synthesis bundle magic");
    p::Budget b(limits); p::wire::Reader reader(wire.substr(5),b);
    SynthesisArtifact a;
    a.source=reader.str(); a.plan=reader.str(); a.problem=reader.str(); a.cost=reader.str();
    a.evidence=reader.str(); a.height=reader.number(';');reader.end();
    return a;
}
}
inline SynthesisArtifact load_general_synthesis(std::string_view wire,const synthesis_detail::g::Plan& plan,
                        const synthesis_detail::g::Problem& problem,const SynthesisCost& cost={},
                        synthesis_detail::p::Limits limits={}) {
    auto a=synthesis_detail::read_bundle(wire,limits);
    synthesis_detail::p::require(a.source.empty(),"not a source-free general synthesis artifact");
    a.program=synthesis_detail::load_program(a,plan,problem,cost,limits);
    synthesis_detail::p::require(serialize_synthesis(a,limits)==wire,"noncanonical synthesis bundle");
    return a;
}
inline SynthesisArtifact load_synthesis(std::string_view wire,std::string_view source,std::size_t height,
                                        const SynthesisCost& cost={},synthesis_detail::p::Limits limits={}) {
    namespace p=synthesis_detail::p; namespace g=synthesis_detail::g;
    auto a=synthesis_detail::read_bundle(wire,limits);
    p::require(a.source==source&&a.height==height,"synthesis source/height mismatch");
    auto joint=g::parse_joint_sygus(source,limits);
    g::Plan plan(p::Theory{},std::move(joint.domain),height,limits);
    a.program=synthesis_detail::load_program(a,plan,joint.problem,cost,limits);
    p::require(serialize_synthesis(a,limits)==wire,"noncanonical synthesis bundle");
    return a;
}
}
