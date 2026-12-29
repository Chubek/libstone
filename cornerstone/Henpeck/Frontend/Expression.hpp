#pragma once
#include "Lexer.hpp"
#include "../Core/Session.hpp"
namespace henpeck {
struct Expr {
    enum class Kind { Name, Number, Unary, Binary, Call, Binder } kind;
    Token token;
    std::vector<Expr> args;
    std::optional<lp::Type> binder_type;
    std::string binder_name;
    std::size_t height=1;
};
using Names=std::map<std::string,lp::Term>;

class ExpressionParser {
protected:
    Lexer lexer_;
    Token tok_;
    lp::Budget budget_;
    std::size_t syntax_depth_=0;
    struct Depth {
        ExpressionParser& parser;
        explicit Depth(ExpressionParser& p):parser(p){p.budget_.depth(++p.syntax_depth_);}
        ~Depth(){--parser.syntax_depth_;}
    };
    void advance(){budget_.tick();tok_=lexer_.next();}
    bool eat(const std::string& s){if(tok_.text!=s||tok_.kind==TokenKind::End)return false;advance();return true;}
    [[noreturn]] void fail(const std::string& msg) const {throw SourceError(tok_.location,msg);}
    Token take(){auto old=tok_;advance();return old;}
    void expect(const std::string& s){if(!eat(s))fail("expected '"+s+"'");}
    std::string name(){if(tok_.kind!=TokenKind::Name)fail("expected identifier");auto s=take().text;lp::check_name(s);return s;}
    lp::Type type(){
        Depth d(*this);
        auto base=lp::Type::integer();
        if(eat("(")){base=type();expect(")");}
        else {
            auto n=name();
            if(n=="Bool")base=lp::Type::boolean();
            else if(n=="Int")base=lp::Type::integer();
            else if(n=="Nat")base=lp::Type::natural();
            else if(n.size()>2&&n.substr(0,2)=="BV"&&n.find_first_not_of("0123456789",2)==std::string::npos){
                if(n.size()>6)fail("bitvector width out of range");
                base=lp::Type::bits(std::stoul(n.substr(2)));
            }else base=lp::Type::named(n);
        }
        if(eat("->"))return lp::Type::arrow(base,type());
        return base;
    }
    static int precedence(const std::string& op){
        if(op=="->")return 1;
        if(op=="||"||op=="\\/")return 2;
        if(op=="&&"||op=="/\\")return 3;
        if(op=="="||op=="=="||op=="!="||op=="<"||op=="<="||op==">"||op==">=")return 4;
        if(op=="+"||op=="-")return 5;
        if(op=="*")return 6;
        return -1;
    }
    Expr checked_expr(Expr e){
        for(const auto& child:e.args)e.height=std::max(e.height,child.height+1);
        budget_.depth(e.height);return e;
    }
    Expr atom(){
        Depth d(*this);auto t=take();
        if(t.text=="("){auto e=expression();expect(")");return e;}
        if(t.text=="!"||t.text=="-")return checked_expr({Expr::Kind::Unary,t,{atom()},{},{}});
        if(t.text=="forall"||t.text=="exists"||t.text=="lambda"){
            auto n=name();expect(":");auto ty=type();
            if(!eat(","))expect(".");
            return checked_expr({Expr::Kind::Binder,t,{expression()},ty,n});
        }
        if(t.kind==TokenKind::Number)return {Expr::Kind::Number,t,{},{},{}};
        if(t.kind!=TokenKind::Name)throw SourceError(t.location,"expected expression");
        if(eat("(")){
            std::vector<Expr> args;
            if(!eat(")")){do{args.push_back(expression());lp::bounded(args.size()<=budget_.limits().nodes,"argument limit");}while(eat(","));expect(")");}
            return checked_expr({Expr::Kind::Call,t,std::move(args),{},{}});
        }
        return {Expr::Kind::Name,t,{},{},{}};
    }
    Expr expression(int min=1){
        Depth d(*this);auto left=atom();
        std::size_t chain=0;
        while(precedence(tok_.text)>=min){
            budget_.depth(++chain);
            auto op=take();int p=precedence(op.text);
            auto right=expression(p+(op.text=="->"?0:1));
            left=checked_expr({Expr::Kind::Binary,op,{std::move(left),std::move(right)},{},{}});
        }
        return left;
    }
public:
    explicit ExpressionParser(std::string_view text,lp::Limits limits):lexer_(text),tok_(),budget_(limits){
        lp::bounded(text.size()<=limits.bytes,"source byte limit");advance();
    }
};

class Elaborate {
    const lp::Theory& theory_;
    lp::Budget budget_;
    std::size_t binder_count_=0;
    static std::optional<lp::Type> builtin_type(const std::string& n){
        if(n=="Int")return lp::Type::integer();
        if(n=="Nat")return lp::Type::natural();
        if(n.size()>2&&n.substr(0,2)=="BV"&&n.find_first_not_of("0123456789",2)==std::string::npos&&n.size()<=6)return lp::Type::bits(std::stoul(n.substr(2)));
        return {};
    }
    std::optional<lp::Type> hint(const Expr& e,const Names& names,std::size_t depth=1){
        budget_.tick();budget_.depth(depth);
        const auto& n=e.token.text;
        if(e.kind==Expr::Kind::Number)return {};
        if(e.kind==Expr::Kind::Name){
            if(n=="true"||n=="false")return lp::Type::boolean();
            auto local=names.find(n);if(local!=names.end())return local->second.type();
            auto global=theory_.constants().find(n);if(global!=theory_.constants().end())return global->second;
        }else if(e.kind==Expr::Kind::Binary){
            if(n=="+"||n=="-"||n=="*"){
                auto a=hint(e.args[0],names,depth+1);return a?a:hint(e.args[1],names,depth+1);
            }
            return lp::Type::boolean();
        }else if(e.kind==Expr::Kind::Unary){
            if(n=="!")return lp::Type::boolean();
            return hint(e.args[0],names,depth+1);
        }else if(e.kind==Expr::Kind::Call){
            if(auto t=builtin_type(n))return t;
            if(n=="succ")return lp::Type::natural();
            if(n=="bvult"||n=="bvule")return lp::Type::boolean();
            if(n=="shl"||n=="lshr"||n=="bvand"||n=="bvor"||n=="bvxor"||n=="bvnot"){
                if(!e.args.empty())return hint(e.args[0],names,depth+1);
            }
            auto local=names.find(n);
            auto global=theory_.constants().find(n);
            std::optional<lp::Type> t=local!=names.end()?std::optional<lp::Type>(local->second.type()):
                global!=theory_.constants().end()?std::optional<lp::Type>(global->second):std::nullopt;
            for(std::size_t i=0;t&&i<e.args.size();++i){
                if(t->kind()!=lp::Sort::Arrow)return {};
                auto next=t->children()[1];t=next;
            }
            return t;
        }else if(e.kind==Expr::Kind::Binder && n!="lambda")return lp::Type::boolean();
        return {};
    }
    lp::Term build(const Expr& e,Names names,std::optional<lp::Type> expected,std::size_t depth){
        budget_.tick();budget_.depth(depth);
        const auto& n=e.token.text;
        const auto make=[&](const Expr& a,std::optional<lp::Type> t={}){return build(a,names,t,depth+1);};
        const auto numeric_type=[&](){
            auto a=hint(e.args.at(0),names);
            if(a)return *a;
            if(e.args.size()>1){auto b=hint(e.args.at(1),names);if(b)return *b;}
            return expected&&lp::numeric(expected->kind())?*expected:lp::Type::integer();
        };
        lp::Term result=lp::Term::truth(false);
        switch(e.kind){
        case Expr::Kind::Number:
            result=lp::Term::number(lp::Integer(n),expected.value_or(lp::Type::integer()));break;
        case Expr::Kind::Name:{
            if(n=="true"||n=="false"){result=lp::Term::truth(n=="true");break;}
            auto local=names.find(n);
            if(local!=names.end()){result=local->second;break;}
            auto constant=theory_.constants().find(n);
            if(constant==theory_.constants().end())throw lp::Error("unresolved name: "+n);
            result=lp::Term::constant(n,constant->second);break;
        }
        case Expr::Kind::Unary:
            result=n=="!"?lp::negate(make(e.args[0],lp::Type::boolean())):
                lp::unary(lp::Op::Neg,make(e.args[0],expected));break;
        case Expr::Kind::Binder:{
            theory_.validate_type(*e.binder_type,budget_);
            // The synthetic free name is not expressible in source. Distinct
            // fresh variables ensure shadowing cannot capture outer binders.
            lp::Term v=lp::Term::free("$hen_b"+std::to_string(binder_count_++),*e.binder_type);
            names.insert_or_assign(e.binder_name,v);
            auto op=n=="forall"?lp::Op::Forall:n=="exists"?lp::Op::Exists:lp::Op::Lambda;
            std::optional<lp::Type> body_type=lp::Type::boolean();
            if(op==lp::Op::Lambda){
                body_type.reset();
                if(expected&&expected->kind()==lp::Sort::Arrow){
                    lp::require(expected->children()[0]==*e.binder_type,"lambda domain mismatch");
                    body_type=expected->children()[1];
                }
            }
            auto body=build(e.args[0],std::move(names),body_type,depth+1);
            result=lp::abstract(op,v,body,budget_);break;
        }
        case Expr::Kind::Binary:{
            if(n=="->"||n=="&&"||n=="/\\"||n=="||"||n=="\\/"){
                auto op=n=="->"?lp::Op::Imp:n=="&&"||n=="/\\"?lp::Op::And:lp::Op::Or;
                result=lp::binary(op,make(e.args[0],lp::Type::boolean()),make(e.args[1],lp::Type::boolean()));break;
            }
            auto t=numeric_type();
            bool eq=n=="="||n=="=="||n=="!=";
            auto a=eq&&!hint(e.args[0],names)&&!hint(e.args[1],names)?make(e.args[0]):make(e.args[0],t);
            auto b=make(e.args[1],a.type());
            if(eq){
                result=lp::equal(a,b);if(n=="!=")result=lp::negate(result);
            }else{
                auto op=n=="+"?lp::Op::Add:n=="-"?lp::Op::Sub:n=="*"?lp::Op::Mul:n=="<"||n==">"?lp::Op::Lt:lp::Op::Le;
                result=lp::binary(op,n==">"||n==">="?b:a,n==">"||n==">="?a:b);
            }break;
        }
        case Expr::Kind::Call:{
            if(auto t=builtin_type(n)){
                lp::require(e.args.size()==1,"numeric annotation expects one argument");result=make(e.args[0],*t);break;
            }
            static const std::map<std::string,lp::Op> ops{{"succ",lp::Op::Succ},{"shl",lp::Op::BvShl},{"lshr",lp::Op::BvLShr},{"bvand",lp::Op::BvAnd},{"bvor",lp::Op::BvOr},{"bvxor",lp::Op::BvXor},{"bvnot",lp::Op::BvNot},{"bvult",lp::Op::BvUlt},{"bvule",lp::Op::BvUle}};
            auto op=ops.find(n);
            if(op!=ops.end()){
                bool unary=n=="succ"||n=="bvnot";lp::require(e.args.size()==(unary?1u:2u),"invalid builtin arity");
                auto t=n=="succ"?lp::Type::natural():numeric_type();auto a=make(e.args[0],t);
                result=unary?lp::unary(op->second,a):lp::binary(op->second,a,make(e.args[1],a.type()));break;
            }
            auto head=e;head.kind=Expr::Kind::Name;head.args.clear();
            result=build(head,names,{},depth+1);
            for(const auto& arg:e.args){
                lp::require(result.type().kind()==lp::Sort::Arrow,"application of nonfunction");
                auto a=make(arg,result.type().children()[0]);result=lp::apply(result,a);
            }
            break;
        }}
        if(expected&&result.type()!=*expected)throw lp::Error("type mismatch: expected "+lp::print(*expected)+", found "+lp::print(result.type()));
        return result;
    }
public:
    Elaborate(const lp::Theory& t,lp::Limits limits):theory_(t),budget_(limits){}
    lp::Term term(const Expr& expr,Names names={},std::optional<lp::Type> expected={}){
        try {
            auto x=build(expr,std::move(names),expected,1);theory_.validate(x,budget_);return x;
        } catch(const lp::Error& e){throw SourceError(expr.token.location,e.what(),e.status());}
    }
};
}
