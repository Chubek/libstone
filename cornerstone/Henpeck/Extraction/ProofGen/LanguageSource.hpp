#pragma once
#include "../../Frontend/Language.hpp"
#include "../../Plugins/DSLGen/Synthesis.hpp"
#include "../../Plugins/CCLog/CCLog.hpp"
#include "Synthesis.hpp"
#include "Target.hpp"

namespace Henpeck::proofgen {
struct LanguageSource {
    Program program;
    Files frontend;
};

// Each syntax family becomes a typed structural fold. The exact HOL
// constructor definitions supply its branch computations, and the original
// DSLGen/CCLog generators supply the companion frontend products.
inline LanguageSource lower_language(std::string_view source, Limits limits={}) {
    namespace plugin=henpeck::plugins;
    namespace hol=Firestone::proof;
    bounded(source.size()<=limits.bytes,"language source byte limit");
    try {
        auto module=henpeck::LanguageParser(source,limits).parse();
        const auto& spec=module.language.language();
        const auto& theory=module.language.theory();
        auto scalar=[](const hol::Type& type){return synthesis_detail::scalar_type(type);};
        std::map<std::string,std::vector<const plugin::Constructor*>,std::less<>> constructors;
        for(const auto& declaration:spec.constructors)constructors[declaration.result].push_back(&declaration);

        Budget budget(limits);
        Program program;
        program.entry="eval_"+spec.start;
        for(const auto& sort:spec.sorts){
            const auto syntax=data_type(sort.name);
            const auto result=scalar(sort.denotation);
            Datatype data{sort.name,{}};
            Expr fold{Op::Fold,result,"",{variable("input",syntax)}};
            for(const auto* declaration:constructors.at(sort.name)){
                const auto symbol=plugin::constructor_symbol(spec,*declaration);
                const auto& definition=theory.definitions().at(symbol);
                hol::Judgment goal{{},hol::equal(hol::Term::constant(symbol,definition.type()),definition)};
                plugin::Law law{declaration->name,goal,
                    hol::certificate(theory,{{hol::Rule::Definition,{},{},symbol}},0,goal,limits)};
                const auto checked=plugin::from_definition(spec,*declaration,theory,law,{},limits);
                budget.tick();

                Constructor constructor{checked.name,{}};
                Expr branch{Op::Branch,result,checked.name};
                std::vector<std::string> recursive_results;
                std::map<hol::Term,std::string> formals;
                for(std::size_t i=0;i<checked.fields.size();++i){
                    const auto& field=checked.fields[i];
                    const auto position=std::to_string(i);
                    const bool recursive=field.sort==sort.name;
                    if(!recursive&&!plugin::scalar(field.sort))
                        throw Error("ProofGen language fold cannot represent cross-family field "+
                                    checked.name+"."+field.name,Status::Unknown);
                    const auto type=module.language.denotation(field.sort);
                    const auto name="field"+position;
                    constructor.fields.push_back(recursive?syntax:scalar(type));
                    branch.names.push_back(name);
                    auto denotation=name;
                    if(recursive){
                        denotation="result"+position;
                        recursive_results.push_back(denotation);
                    }
                    formals.emplace(hol::Term::free(field.name,type),std::move(denotation));
                }
                branch.names.insert(branch.names.end(),recursive_results.begin(),recursive_results.end());
                branch.kids.push_back(synthesis_detail::lower(checked.semantics,formals,budget));
                data.constructors.push_back(std::move(constructor));
                fold.kids.push_back(std::move(branch));
            }
            program.data.push_back(std::move(data));
            program.functions.push_back({"eval_"+sort.name,{{"input",syntax}},result,std::move(fold)});
        }
        verify(program,limits);

        auto cc=plugin::CCLog(module.language).generate(module.laws);
        const auto dsl=plugin::DSLGen(module.language).generate(module.laws);
        for(const auto& [name,bytes]:dsl){
            auto [position,inserted]=cc.emplace(name,bytes);
            require(inserted||position->second==bytes,"frontend products disagree");
        }
        plugin::bound_bundle(cc,limits);
        return {std::move(program),Files(std::make_move_iterator(cc.begin()),std::make_move_iterator(cc.end()))};
    }catch(const henpeck::SourceError& error){
        throw Error(error.what(),error.status());
    }
}

inline std::string serialize_language_frontend(const Files& files, Limits producer={}) {
    wire_detail::Writer writer("HPLF1;",producer);
    for(auto bound:{producer.steps,producer.nodes,producer.bytes,producer.depth,producer.bits,producer.assignments})
        writer.count(bound);
    bounded(files.size()<=producer.nodes,"language frontend file count limit");
    writer.count(files.size());
    for(const auto& [name,bytes]:files){
        require(safe_artifact_name(name)&&name.find('/')==name.npos,"invalid language frontend file");
        writer.field(name);
        writer.field(bytes);
    }
    return writer.take();
}

struct LanguageFrontend {
    Limits producer;
    Files files;
};
inline LanguageFrontend deserialize_language_frontend(std::string_view text,Limits limits={}) {
    wire_detail::Reader reader(text,"HPLF1;",limits);
    Limits producer{reader.count(limits.steps),reader.count(limits.nodes),reader.count(limits.bytes),
                    reader.count(limits.depth),reader.count(limits.bits),reader.count(limits.assignments)};
    Files files;
    const auto count=reader.count(producer.nodes);
    for(std::size_t i=0;i<count;++i){
        auto name=reader.field();
        require(files.emplace(std::move(name),reader.field()).second,"duplicate language frontend file");
    }
    reader.end();
    require(serialize_language_frontend(files,producer)==text,"noncanonical language frontend");
    return {producer,std::move(files)};
}
}
