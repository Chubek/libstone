#pragma once
#include "General.hpp"
#include "Sygus.hpp"

namespace henpeck::algorithms::synthesis::general {
// Convert the scalar SyGuS grammar to the generic typed template IR.
inline Target from_scalar(std::string name,const Grammar& grammar,std::vector<p::Term> formals){
    Target target{std::move(name),grammar.start,std::move(formals),{}};
    std::map<std::string,p::Type> types;
    for(const auto& nt:grammar.nonterminals)p::require(types.emplace(nt.name,nt.type).second,"duplicate grammar sort");
    for(const auto& nt:grammar.nonterminals){
        Category category{nt.name,nt.type,{}};
        for(const auto& rule:nt.productions){
            if(rule.terminal){
                p::require(!rule.op&&rule.children.empty(),"invalid grammar leaf");
                category.rules.push_back({*rule.terminal,{}});continue;
            }
            std::vector<Hole> holes;std::vector<p::Term> args;
            for(std::size_t i=0;i<rule.children.size();++i){
                auto type=types.find(rule.children[i]);p::require(type!=types.end(),"unknown grammar category");
                auto name_="$joint.hole."+std::to_string(i);
                while(std::any_of(target.formals.begin(),target.formals.end(),[&](const auto& formal){return formal.symbol()==name_;}))name_+="_";
                auto hole=p::Term::free(name_,type->second);
                holes.push_back({hole,rule.children[i]});args.push_back(hole);
            }
            p::require(rule.op?supported(*rule.op):args.size()==1,"invalid scalar rule");
            auto term=rule.op?p::Term::apply(*rule.op,args):args.front();
            category.rules.push_back({std::move(term),std::move(holes)});
        }
        target.categories.push_back(std::move(category));
    }
    return target;
}
struct JointProblem {Domain domain;Problem problem;};
inline JointProblem parse_joint_sygus(std::string_view source,p::Limits limits={}){
    using namespace sygus_detail;
    p::Budget b(limits);Reader reader(source,b);
    Domain domain;std::vector<p::Term> vars;std::vector<p::Type> outputs;
    std::vector<Sexp> constraints,assumptions;
    std::map<std::string,std::size_t> functions;std::set<std::string> names;
    bool checked=false,logic=false;
    while(!reader.done()){
        auto root=reader.read();const auto& xs=list(root);
        p::require(!checked&&!xs.empty(),"trailing command after check-synth");
        const auto cmd=atom(xs[0]);
        if(cmd=="set-logic"){
            p::require(!logic&&xs.size()==2&&(atom(xs[1])=="ALL"||atom(xs[1])=="LIA"||atom(xs[1])=="NIA"||atom(xs[1])=="BV"),"unsupported or repeated logic");
            logic=true;
        }else if(cmd=="synth-fun"){
            p::require(xs.size()==5||xs.size()==6,"expected explicit synth-fun grammar");
            p::bounded(domain.targets.size()<64,"joint target limit");
            const auto name=atom(xs[1]);symbol(name);
            p::require(names.insert(name).second,"duplicate function");
            std::vector<p::Term> params;std::set<std::string> local;
            for(const auto& f:list(xs[2])){
                const auto& d=list(f);p::require(d.size()==2,"invalid formal declaration");
                p::bounded(params.size()<64,"formal limit");
                auto n=atom(d[0]);symbol(n);
                p::require(n!=name&&local.insert(n).second,"duplicate/reserved formal");
                params.push_back(p::Term::free(n,type(d[1],b)));
            }
            auto output=type(xs[3],b);
            auto remaining=limits;remaining.steps-=b.used();
            GrammarReader grammar_reader(source.substr(xs.back().begin,xs.back().end-xs.back().begin),params,remaining);
            auto grammar=grammar_reader.parse();b.tick(grammar_reader.steps());
            p::require(!grammar.nonterminals.empty()&&grammar.nonterminals.front().type==output,"grammar output mismatch");
            if(xs.size()==6){
                const auto& ds=list(xs[4]);p::require(ds.size()==grammar.nonterminals.size(),"grammar predeclaration count");
                for(std::size_t i=0;i<ds.size();++i){
                    const auto& d=list(ds[i]);p::require(d.size()==2&&atom(d[0])==grammar.nonterminals[i].name&&type(d[1],b)==grammar.nonterminals[i].type,"grammar predeclaration mismatch");
                }
            }
            for(const auto& nt:grammar.nonterminals){symbol(nt.name);p::require(nt.type.kind()!=p::Sort::Nat&&!local.count(nt.name),"invalid SyGuS nonterminal");}
            functions.emplace(name,domain.targets.size());
            domain.targets.push_back(from_scalar(name,grammar,std::move(params)));outputs.push_back(output);
        }else if(cmd=="declare-var"){
            p::require(xs.size()==3,"invalid declare-var");p::bounded(vars.size()<64,"variable limit");
            auto name=atom(xs[1]);symbol(name);p::require(names.insert(name).second,"duplicate variable");
            vars.push_back(p::Term::free(name,type(xs[2],b)));
        }else if(cmd=="constraint"||cmd=="assume"){
            p::require(xs.size()==2,"invalid constraint");(cmd=="constraint"?constraints:assumptions).push_back(xs[1]);
        }else if(cmd=="check-synth"){p::require(xs.size()==1,"invalid check-synth");checked=true;}
        else throw p::Error("unsupported SyGuS command: "+cmd);
    }
    p::require(checked&&!functions.empty()&&!constraints.empty(),"incomplete joint SyGuS program");
    std::vector<Call> calls;
    const std::vector<p::Term> empty;
    Elaborator elab(b,vars,"",empty,p::Term::free("$unused",p::Type::boolean()));
    elab.set_external([&](const std::string& name,const std::vector<p::Term>& args)->std::optional<p::Term>{
        auto it=functions.find(name);if(it==functions.end())return {};
        const auto i=it->second;
        const auto& formal=domain.targets[i].formals;
        p::require(args.size()==formal.size(),"joint call arity mismatch");
        for(std::size_t j=0;j<args.size();++j)p::require(args[j].type()==formal[j].type(),"joint call argument sort mismatch");
        p::bounded(calls.size()<std::min<std::size_t>(256,limits.nodes),"joint application limit");
        auto fresh="$joint.call."+std::to_string(calls.size());
        while(names.count(fresh))fresh+="_";
        names.insert(fresh);
        auto result=p::Term::free(fresh,outputs[i]);calls.push_back({i,result,args});return result;
    });
    p::Judgment judgment{{},p::Term::truth(true)};
    for(const auto& e:assumptions){auto t=elab.term(e);p::require(t.type()==p::Type::boolean(),"non-Boolean assumption");judgment.assumptions.insert(t);}
    p::require(calls.empty(),"assumption must not call targets");
    for(const auto& e:constraints)judgment.conclusion=p::conjunction(judgment.conclusion,elab.term(e));
    std::set<std::size_t> used;for(const auto& c:calls)used.insert(c.target);
    p::require(used.size()==domain.targets.size(),"constraint omits a synthesis target");
    for(const auto& target:domain.targets)(void)validate_target(p::Theory{},target,b);
    return {std::move(domain),{std::move(vars),std::move(calls),std::move(judgment)}};
}
}
