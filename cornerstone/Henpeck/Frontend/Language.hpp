#pragma once
#include "Script.hpp"
#include "../Plugins/Generators.hpp"
namespace henpeck {

struct LanguageModule {
    plugins::CompiledLanguage language;
    std::vector<plugins::Law> laws;
};

class LanguageParser : private ExpressionParser {
    plugins::Language language_;
    std::map<std::string,lp::Type> sorts_;
    lp::Limits limits_;
    std::optional<plugins::CompiledLanguage> compiled_;
    std::optional<Session> session_;
    std::vector<plugins::Law> laws_;
    Names aliases_;
    void compile(){
        if(compiled_)return;
        compiled_.emplace(language_,lp::Theory{},limits_);
        session_.emplace(compiled_->theory(),lp::Policy{},limits_);
        // Each declared denotation can provide an independently replayable
        // definition theorem. User laws are additional checked obligations,
        // not the source of authority for generated language behavior.
        for(const auto& c:language_.constructors){
            auto symbol=plugins::constructor_symbol(language_,c);
            const auto& rhs=compiled_->theory().definitions().at(symbol);
            auto head=lp::Term::constant(symbol,rhs.type());
            aliases_.emplace("eval_"+c.name,head);
            lp::Judgment j{{},lp::equal(head,rhs)};
            auto name=c.name+"_definition";
            auto cert=lp::certificate(compiled_->theory(),{{lp::Rule::Definition,{},{},symbol}},0,j,limits_);
            session_->admit(name,j,cert);laws_.push_back({name,j,std::move(cert)});
        }
    }
    lp::Type denotation(const std::string& n){
        if(plugins::scalar(n))return plugins::scalar_type(n);
        auto i=sorts_.find(n);if(i==sorts_.end())fail("unknown syntax sort: "+n);return i->second;
    }
    void add_sort(){
        if(compiled_)fail("sort declarations must precede laws");
        auto n=name();expect(":");auto t=type();expect(";");
        if(!sorts_.emplace(n,t).second)fail("duplicate syntax sort");
        language_.sorts.push_back({n,t});lp::bounded(language_.sorts.size()<=128,"syntax sort limit");
    }
    void constructor(){
        if(compiled_)fail("constructor declarations must precede laws");
        auto n=name();expect("(");std::vector<plugins::Field> fields;Names names;
        if(!eat(")")){
            do{
                auto f=name();expect(":");auto s=name();
                if(!names.emplace(f,lp::Term::free(f,denotation(s))).second)fail("duplicate field");
                fields.push_back({f,s});lp::bounded(fields.size()<=32,"constructor arity");
            }while(eat(","));
            expect(")");
        }
        expect(":");auto result=name();expect("=");auto e=expression();expect(";");
        auto semantics=Elaborate(lp::Theory{},limits_).term(e,names,denotation(result));
        language_.constructors.push_back({n,result,std::move(fields),std::move(semantics)});
        lp::bounded(language_.constructors.size()<=1024,"constructor count limit");
    }
    void law(){
        compile();
        auto n=name();expect(":");auto e=expression();
        auto j=lp::Judgment{{},Elaborate(compiled_->theory(),limits_).term(e,aliases_,lp::Type::boolean())};
        expect("proof");expect("{");std::vector<ScriptStep> steps;
        while(!eat("}")){
            auto command=tok_;if(command.kind!=TokenKind::Name)fail("expected tactic");
            advance();ScriptStep step{command,{},{}};
            if(command.text=="intro"){if(tok_.kind==TokenKind::Name)step.argument=name();}
            else if(command.text=="exact"||command.text=="apply"||command.text=="axiom")step.argument=name();
            else if(command.text=="witness")step.expression=expression();
            expect(";");steps.push_back(std::move(step));
            lp::bounded(steps.size()<=limits_.nodes,"tactic count limit");
        }
        eat(";");
        auto cert=Script(*session_,steps).prove(j);
        session_->admit(n,j,cert);laws_.push_back({n,j,std::move(cert)});
    }
public:
    explicit LanguageParser(std::string_view input,lp::Limits limits={}):ExpressionParser(input,limits),limits_(limits){}
    LanguageModule parse(){
        expect("language");language_.name=name();expect("{");expect("root");language_.start=name();expect(";");
        while(!eat("}")){
            auto loc=tok_.location;
            try{
                if(eat("sort"))add_sort();
                else if(eat("constructor"))constructor();
                else if(eat("law"))law();
                else fail("expected syntax sort, constructor or law");
            }catch(const lp::Error& e){throw SourceError(loc,e.what());}
        }
        compile();
        if(tok_.kind!=TokenKind::End)fail("trailing language tokens");
        return {std::move(*compiled_),std::move(laws_)};
    }
};
}
