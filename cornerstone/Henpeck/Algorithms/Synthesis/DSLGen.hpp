#pragma once
#include "Synthesis.hpp"
#include "../../Plugins/DSLGen/DSLGen.hpp"

namespace henpeck::algorithms::synthesis {
// Feed a grammar-directed candidate into the existing checked constructor
// generator. The original CEGIS certificate is replayed, then transported to
// the extended theory and to the exact generated call by definitional
// conversion. The emitter remains subject to its normal open obligations.
struct DSLResult {
    plugins::CompiledLanguage model;
    plugins::Law law;
};
inline DSLResult materialize(const p::Theory& base,const Query& query,const Result& result,
                             plugins::Language language,plugins::Constructor signature,
                             p::Policy policy={},p::Limits limits={}){
    p::require(result.candidate.has_value()&&result.proof.has_value(),"no synthesized candidate");
    p::require(verify(base,query,*result.candidate,*result.proof,policy,limits),"synthesized proof replay failed");
    auto denotation=[&](const std::string& sort){
        if(plugins::scalar(sort))return plugins::scalar_type(sort);
        for(const auto& item:language.sorts)if(item.name==sort)return item.denotation;
        throw p::Error("unknown constructor sort");
    };
    const auto& formals=query.function?query.function->parameters:query.inputs;
    p::require(signature.fields.size()==formals.size()&&denotation(signature.result)==query.result.type(),
               "constructor/query signature mismatch");
    for(std::size_t i=0;i<formals.size();++i)
        p::require(p::Term::free(signature.fields[i].name,denotation(signature.fields[i].sort))==formals[i],
                   "constructor input/query binding mismatch");
    signature.semantics=*result.candidate;
    auto symbol=plugins::constructor_symbol(language,signature);
    language.constructors.push_back(std::move(signature));
    plugins::CompiledLanguage model(std::move(language),base,limits);
    auto constructor=p::Term::constant(symbol,model.theory().definitions().at(symbol).type());
    p::Budget b(limits);
    p::Substitution instances;
    if(query.function){
        for(const auto& site:query.function->applications){
            auto call=constructor;
            for(const auto& arg:site.arguments)
                call=p::binary(p::Op::Apply,call,p::substitute(arg,instances,b));
            instances.emplace(site.placeholder,std::move(call));
        }
    }else{
        auto call=constructor;
        for(const auto& arg:query.inputs)call=p::binary(p::Op::Apply,call,arg);
        instances.emplace(query.result,std::move(call));
    }
    p::Judgment goal{query.specification.assumptions,p::substitute(query.specification.conclusion,instances,b)};
    auto nodes=result.proof->nodes;
    p::bounded(nodes.size()<limits.nodes&&limits.nodes-nodes.size()>=2,"synthesis materialization proof limit");
    auto old=result.proof->claim.conclusion;
    nodes.emplace_back(p::Rule::Convert,std::vector<p::ProofId>{},std::vector<p::Term>{old,goal.conclusion});
    auto eq=nodes.size()-1;
    nodes.emplace_back(p::Rule::EqMp,std::vector<p::ProofId>{eq,result.proof->root});
    auto root=nodes.size()-1;
    auto cert=p::certificate(model.theory(),std::move(nodes),root,goal,limits);
    plugins::Law law{"cegis_synthesized",goal,std::move(cert)};
    (void)model.check(law,policy);
    return {std::move(model),std::move(law)};
}
}
