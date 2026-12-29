#pragma once
#include "Script.hpp"
namespace henpeck {
struct SourceResult { std::string theory_name; Session session; };
class Parser : private ExpressionParser {
    Session session_;
    std::string theory_name_;
    std::vector<std::string> imports_;
    lp::Term term(std::optional<lp::Type> expected={}){
        auto e=expression();return Elaborate(session_.theory(),session_.limits()).term(e,{},expected);
    }
    void definition(){
        auto identifier=name();std::vector<std::pair<std::string,lp::Type>> params;
        if(eat("(")){
            if(!eat(")")){
                do{auto n=name();expect(":");params.emplace_back(n,type());lp::bounded(params.size()<=session_.limits().depth,"definition parameter limit");}while(eat(","));
                expect(")");
            }
        }
        expect(":");auto result_type=type();expect("=");
        auto e=expression();
        // Elaborate the entire parameter binding, not a closed body with
        // accidental global variables. Enforce result type via arrow chain.
        for(auto it=params.rbegin();it!=params.rend();++it){
            Token binder{TokenKind::Name,"lambda",e.token.location};
            e=checked_expr({Expr::Kind::Binder,binder,{std::move(e)},it->second,it->first});
            result_type=lp::Type::arrow(it->second,result_type);
        }
        auto rhs=Elaborate(session_.theory(),session_.limits()).term(e,{},result_type);
        session_.definition(identifier,rhs);expect(";");
    }
    void theorem(){
        auto identifier=name();expect(":");
        auto proposition=term(lp::Type::boolean());lp::Judgment goal{{},proposition};
        expect("proof");expect("{");std::vector<ScriptStep> steps;
        while(!eat("}")){
            auto command=tok_;if(command.kind!=TokenKind::Name)fail("expected tactic");
            advance();ScriptStep step{command,{},{}};
            if(command.text=="intro"){
                if(tok_.kind==TokenKind::Name)step.argument=name();
            }else if(command.text=="exact"||command.text=="apply"||command.text=="axiom")step.argument=name();
            else if(command.text=="witness")step.expression=expression();
            expect(";");steps.push_back(std::move(step));
            lp::bounded(steps.size()<=session_.limits().nodes,"tactic count limit");
        }
        eat(";");
        auto cert=Script(session_,steps).prove(goal);
        session_.admit(identifier,goal,std::move(cert));
    }
public:
    Parser(std::string_view input,Session session,std::vector<std::string> imports)
        :ExpressionParser(input,session.limits()),session_(std::move(session)),imports_(std::move(imports)){}
    SourceResult parse(){
        expect("theory");theory_name_=name();expect(":");
        auto logic=name();
        // Separate foundations: never interpret a DTT claim as HOL.
        if(logic=="HOL"&&session_.theory().logic()!=lp::Logic::ClassicalHOL)fail("HOL source requires classical session");
        if(logic=="IHOL"&&session_.theory().logic()!=lp::Logic::IntuitionisticHOL)fail("IHOL source requires intuitionistic session");
        if(logic!="HOL"&&logic!="IHOL")fail("unknown source foundation");
        expect("{");
        while(!eat("}")){
            auto position=tok_.location;
            try {
                if(eat("import")){
                    auto module=name();
                    if(std::find(imports_.begin(),imports_.end(),module)==imports_.end())fail("unavailable import: "+module);
                    expect(";");
                }else if(eat("sort")){session_.sort(name());expect(";");}
                else if(eat("constant")){auto n=name();expect(":");session_.constant(n,type());expect(";");}
                else if(eat("def"))definition();
                else if(eat("axiom")){auto n=name();expect(":");session_.axiom(n,term(lp::Type::boolean()));expect(";");}
                else if(eat("theorem"))theorem();
                else fail("expected import, sort, constant, def, axiom or theorem");
            }catch(const lp::Error& e){throw SourceError(position,e.what());}
        }
        if(tok_.kind!=TokenKind::End)fail("unexpected trailing tokens");
        return {theory_name_,std::move(session_)};
    }
};

// Workspace supports explicit ordered imports into a single monotonic theory
// environment. Source modules are transactional. No implicit file access or
// shadowing; the caller explicitly supplies each module in dependency order.
class Workspace {
    Session current_;
    std::vector<std::string> modules_;
public:
    explicit Workspace(Session session=Session{}):current_(std::move(session)){}
    const Session& session() const noexcept {return current_;}
    const auto& modules() const noexcept {return modules_;}
    void load(std::string_view input){
        auto parsed=Parser(input,current_,modules_).parse();
        lp::require(std::find(modules_.begin(),modules_.end(),parsed.theory_name)==modules_.end(),"duplicate theory module");
        modules_.push_back(parsed.theory_name);
        current_=std::move(parsed.session);
    }
};
}
