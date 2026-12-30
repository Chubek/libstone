#pragma once
#include "Lexer.hpp"
#include "../Inductives/Inductive.hpp"

namespace henpeck {
namespace lp = Firestone::proof;
namespace dt = Firestone::proof::dtt;
namespace ind = Henpeck::inductive;
struct DependentModule {
    std::string name;
    // FSD1 base terms or FHI1 signature-bearing terms. No HOL theorem
    // conversion or unchecked named proofs crosses this boundary.
    std::map<std::string,std::string> artifacts;
};

class DependentParser {
    Lexer lexer_;
    Token tok_;
    lp::Budget budget_;
    std::vector<ind::Family> families_;
    std::vector<ind::Constructor> constructors_;
    std::map<std::string,dt::Expr> terms_;
    std::map<std::string,std::string> artifacts_;
    std::optional<ind::Signature> signature_;
    bool checked_=false;

    void advance(){budget_.tick();tok_=lexer_.next();}
    bool eat(const std::string& s){if(tok_.kind==TokenKind::End||tok_.text!=s)return false;advance();return true;}
    [[noreturn]] void fail(const std::string& s) const {throw SourceError(tok_.location,s);}
    void expect(const std::string& s){if(!eat(s))fail("expected '"+s+"'");}
    std::string name(){
        if(tok_.kind!=TokenKind::Name)fail("expected name");
        auto s=tok_.text;lp::check_name(s);advance();return s;
    }
    std::size_t number(){
        if(tok_.kind!=TokenKind::Number||tok_.text.size()>5)fail("expected bounded natural literal");
        auto n=std::stoul(tok_.text);advance();return n;
    }
    std::optional<std::size_t> family_id(const std::string& n)const{
        for(std::size_t i=0;i<families_.size();++i) if(families_[i].name==n)return i;
        return {};
    }
    std::optional<std::size_t> constructor_id(const std::string& n)const{
        for(std::size_t i=0;i<constructors_.size();++i)if(constructors_[i].name==n)return i;
        return {};
    }
    static bool reserved(const std::string& n){
        static const std::set<std::string> names{"Nat","zero","Type","pi","lam","sigma","let","app","pair","fst","snd","succ","rec","Id","refl","J","elim","cases"};
        return names.count(n)!=0||(n.size()>4&&n.substr(0,4)=="Type"&&n.find_first_not_of("0123456789",4)==std::string::npos);
    }
    void check_fresh(const std::string& n) const{
        if(reserved(n)||family_id(n)||constructor_id(n)||terms_.count(n))fail("duplicate or reserved dependent declaration: "+n);
    }
    void case_binders(std::vector<std::string>& locals,std::size_t count){
        expect("(");
        std::set<std::string> binders;
        if(!eat(")")){
            do{
                if(binders.size()==count)fail("too many case binders");
                auto binder=name();
                if(reserved(binder)||!binders.insert(binder).second)fail("duplicate or reserved case binder: "+binder);
                locals.push_back(std::move(binder));
            }while(eat(","));
            expect(")");
        }
        if(binders.size()!=count)fail("too few case binders");
        expect("=>");
    }
    dt::Expr case_motive(std::size_t fid,std::vector<std::string> locals,std::size_t depth){
        if(eat(":"))return expression(locals,depth);
        const auto count=signature_->families()[fid].index_count;
        case_binders(locals,count+1);
        std::vector<dt::Expr> indices;
        for(std::size_t i=count;i>0;--i)indices.push_back(dt::var(i-1));
        auto body=expression(locals,depth+count+1);
        auto motive=dt::lam(ind::family(fid,std::move(indices)),body);
        for(std::size_t i=0;i<count;++i)motive=dt::lam(dt::nat(),motive);
        return motive;
    }
    dt::Expr case_method(std::size_t cid,const std::vector<dt::Expr>& motives,
                         std::vector<std::string> locals,std::size_t depth){
        if(eat(":"))return expression(locals,depth);
        const auto& fields=signature_->constructors()[cid].fields;
        std::size_t recursive=0;for(const auto& f:fields)recursive+=ind::hypotheses(f);
        const auto count=fields.size()+static_cast<std::size_t>(recursive);
        case_binders(locals,count);
        auto telescope=ind::detail::branch_type(*signature_,cid,motives,budget_);
        auto body=expression(locals,depth+count);
        std::vector<dt::Expr> domains;
        const auto* binder=&telescope;
        for(std::size_t i=0;i<count;++i){
            domains.push_back(binder->args()[0]);
            binder=&binder->args()[1];
        }
        for(auto i=domains.rbegin();i!=domains.rend();++i)body=dt::lam(*i,body);
        return body;
    }
    dt::Expr expression(std::vector<std::string> locals={},std::size_t depth=1){
        budget_.depth(depth);budget_.tick();
        if(tok_.kind==TokenKind::Number){
            auto n=number();lp::bounded(n<budget_.limits().depth,"dependent numeral depth limit");budget_.depth(n+1);auto term=dt::zero();
            while(n--){budget_.tick();term=dt::succ(term);}return term;
        }
        auto n=name();
        // Named binders are desugared to de Bruijn indices at this boundary.
        for(std::size_t i=locals.size();i>0;--i)if(locals[i-1]==n)return dt::var(locals.size()-i);
        if(n=="Nat")return dt::nat();
        if(n=="zero")return dt::zero();
        if(n.size()>4&&n.substr(0,4)=="Type"&&n.find_first_not_of("0123456789",4)==std::string::npos){
            if(n.size()>8)fail("universe level limit");
            return dt::universe(std::stoul(n.substr(4)));
        }
        if(n=="pi"||n=="lam"||n=="sigma"||n=="let"){
            expect("(");auto variable=name();if(reserved(variable))fail("reserved binder name");expect(":");
            auto domain=expression(locals,depth+1);
            std::optional<dt::Expr> value;
            if(n=="let"){expect("=");value=expression(locals,depth+1);}
            expect(",");locals.push_back(variable);
            auto body=expression(locals,depth+1);expect(")");
            if(n=="let")return dt::Expr::make(dt::Kind::Let,{domain,*value,body});
            return dt::Expr::make(n=="pi"?dt::Kind::Pi:n=="lam"?dt::Kind::Lambda:dt::Kind::Sigma,{domain,body});
        }
        if(n=="cases"){
            // Named, exhaustive constructor methods are elaborated into the
            // existing dependent eliminator. Names, unlike positional elim
            // arguments, make missing, duplicate and reordered branches explicit.
            if(!signature_)fail("cases requires an admitted inductive signature");
            expect("(");auto f=family_id(name());if(!f)fail("unknown case family");expect(",");
            auto scrutinee=expression(locals,depth+1);expect(",");expect("motives");expect("(");
            std::vector<std::optional<dt::Expr>> motives(families_.size()),methods(constructors_.size());
            if(!eat(")")){
                do{
                    auto i=family_id(name());if(!i||motives[*i])fail("unknown or duplicate case motive");
                    motives[*i]=case_motive(*i,locals,depth+1);
                }while(eat(","));
                expect(")");
            }
            std::vector<dt::Expr> ms,bs;
            for(std::size_t i=0;i<motives.size();++i){
                if(!motives[i])fail("missing case motive: "+families_[i].name);
                ms.push_back(*motives[i]);
            }
            expect(",");expect("branches");expect("(");
            if(!eat(")")){
                do{
                    auto i=constructor_id(name());if(!i||methods[*i])fail("unknown or duplicate constructor branch");
                    methods[*i]=case_method(*i,ms,locals,depth+1);
                }while(eat(","));
                expect(")");
            }
            expect(")");
            for(std::size_t i=0;i<methods.size();++i){
                if(!methods[i])fail("missing constructor branch: "+constructors_[i].name);
                bs.push_back(*methods[i]);
            }
            return ind::eliminate(*f,ms,bs,std::move(scrutinee));
        }
        if(auto i=terms_.find(n);i!=terms_.end())return i->second; // closed, admitted term
        std::vector<dt::Expr> args;
        std::optional<std::size_t> elim;
        if(eat("(")){
            if(n=="elim"){
                auto f=name();elim=family_id(f);if(!elim)fail("unknown eliminated family");expect(",");
            }
            if(!eat(")")){
                do{args.push_back(expression(locals,depth+1));lp::bounded(args.size()<=64,"dependent application arity limit");}while(eat(","));
                expect(")");
            }
        }else fail("unknown dependent term or expected application: "+n);
        if(elim)return dt::Expr::make(dt::Kind::Eliminate,std::move(args),*elim);
        if(auto f=family_id(n))return ind::family(*f,std::move(args));
        if(auto c=constructor_id(n))return ind::construct(*c,std::move(args));
        static const std::map<std::string,dt::Kind> operators{{"app",dt::Kind::Apply},{"pair",dt::Kind::Pair},{"fst",dt::Kind::First},{"snd",dt::Kind::Second},{"succ",dt::Kind::Succ},{"rec",dt::Kind::NatRec},{"Id",dt::Kind::Id},{"refl",dt::Kind::Refl},{"J",dt::Kind::J}};
        auto i=operators.find(n);if(i==operators.end())fail("unknown dependent operator: "+n);
        return dt::Expr::make(i->second,std::move(args));
    }
    void add_family(){
        if(checked_)fail("signature declarations must precede theorems");
        auto n=name();check_fresh(n);expect("(");auto count=number();expect(")");expect(";");
        families_.push_back({n,count});
        lp::bounded(families_.size()<=16,"family declaration limit");
    }
    void add_constructor(){
        if(checked_)fail("signature declarations must precede theorems");
        auto n=name();check_fresh(n);expect("(");
        std::vector<std::string> locals;std::vector<ind::Field> fields;
        if(!eat(")")){
            do{
                auto field=name();if(reserved(field)||std::find(locals.begin(),locals.end(),field)!=locals.end())fail("duplicate or reserved constructor parameter");
                expect(":");auto t=expression(locals);
                if(t.kind()==dt::Kind::Family)fields.push_back(ind::Field::recursive(t.index(),t.args()));
                else if((t.kind()==dt::Kind::Sigma||t.kind()==dt::Kind::Pi)&&ind::positive_leaves(t))fields.push_back(ind::Field::positive(t));
                else fields.push_back(ind::Field::data(t));
                locals.push_back(field);
                lp::bounded(fields.size()<=16,"constructor field limit");
            }while(eat(","));
            expect(")");
        }
        expect(":");auto result=expression(locals);expect(";");
        lp::require(result.kind()==dt::Kind::Family,"constructor result must be an inductive family");
        constructors_.push_back({n,result.index(),std::move(fields),result.args()});
        lp::bounded(constructors_.size()<=32,"constructor declaration limit");
    }
    void finish_signature(){
        if(checked_)return;
        if(!families_.empty())signature_=ind::Signature::admit(families_,constructors_,budget_);
        checked_=true;
    }
    void theorem(){
        finish_signature();
        auto n=name();check_fresh(n);expect(":");auto expected=expression();expect("=");auto proof=expression();expect(";");
        std::string bytes;
        if(signature_){
            auto checked=ind::Checker(*signature_).check_with_budget(proof,expected,budget_);
            if(!checked)throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
            bytes=ind::serialize(*checked.checked,budget_.limits());
        }else{
            auto checked=dt::Checker().check_with_budget(proof,expected,budget_);
            if(!checked)throw lp::Error(checked.diagnostic.message,checked.diagnostic.status);
            bytes=dt::serialize(proof,expected,budget_.limits());
        }
        terms_.emplace(n,proof);artifacts_.emplace(n,std::move(bytes));
    }
public:
    explicit DependentParser(std::string_view source,lp::Limits limits={}):lexer_(source),tok_(),budget_(limits){
        lp::bounded(source.size()<=limits.bytes,"source byte limit");advance();
    }
    DependentModule parse(){
        expect("theory");auto module=name();expect(":");expect("DTT");expect("{");
        while(!eat("}")){
            auto loc=tok_.location;
            try{
                if(eat("family"))add_family();
                else if(eat("constructor"))add_constructor();
                else if(eat("theorem"))theorem();
                else fail("expected family, constructor or theorem");
            }catch(const lp::Error& e){throw SourceError(loc,e.what(),e.status());}
        }
        finish_signature();
        if(tok_.kind!=TokenKind::End)fail("unexpected trailing tokens");
        return {module,std::move(artifacts_)};
    }
};
}
