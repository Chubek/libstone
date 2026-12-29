#pragma once
#include "Synthesis.hpp"
namespace henpeck::algorithms::synthesis {
// Legacy grouped SyGuS grammar excerpt, not a complete SMT-LIB or SyGuS
// command parser. The first nonterminal is the start. Productions are
// leaf inputs/literals, nonterminal references, or operator applications.
// Input declarations and the semantic specification come from Query.
class GrammarReader {
    std::string_view text_;
    std::size_t i_=0;
    p::Budget b_;
    const std::vector<p::Term>& inputs_;
    void white(){
        while(i_<text_.size()){
            b_.tick();char c=text_[i_];
            if(c==' '||c=='\t'||c=='\r'||c=='\n'){++i_;continue;}
            if(c==';'){while(i_<text_.size()&&text_[i_]!='\n'){++i_;b_.tick();}continue;}
            break;
        }
    }
    bool take(char c){white();if(i_<text_.size()&&text_[i_]==c){++i_;return true;}return false;}
    void expect(char c){p::require(take(c),"grammar punctuation expected");}
    bool end(){white();return i_==text_.size();}
    std::string atom(){
        white();auto begin=i_;
        while(i_<text_.size()){
            char c=text_[i_];
            if(c=='('||c==')'||c==' '||c=='\t'||c=='\r'||c=='\n'||c==';')break;
            p::require(static_cast<unsigned char>(c)>=33&&static_cast<unsigned char>(c)<=126,"invalid grammar byte");
            b_.tick();++i_;
        }
        p::require(i_>begin&&i_-begin<=4096,"invalid grammar atom");
        return std::string(text_.substr(begin,i_-begin));
    }
    static bool digits(std::string_view x){
        return !x.empty()&&std::all_of(x.begin(),x.end(),[](char c){return c>='0'&&c<='9';});
    }
    std::size_t width(){
        auto x=atom();p::require(digits(x)&&x.size()<=4,"invalid bitvector width");
        auto n=std::stoul(x);
        p::require(n>0&&n<=4096,"bitvector width out of range");
        p::bounded(n<=b_.limits().bits,"bitvector width budget");
        return n;
    }
    p::Type type(){
        if(take('(')){
            p::require(atom()=="_"&&atom()=="BitVec","expected indexed BitVec sort");
            auto w=width();expect(')');return p::Type::bits(w);
        }
        auto t=atom();
        if(t=="Bool")return p::Type::boolean();
        if(t=="Int")return p::Type::integer();
        if(t=="Nat")return p::Type::natural(); // Henpeck extension
        throw p::Error("unsupported grammar sort");
    }
    p::Term integer(const std::string& x,const p::Type& type){
        auto k=type.kind();
        p::require(k==p::Sort::Int||k==p::Sort::Nat,"integer terminal sort mismatch");
        auto body=std::string_view(x);
        bool negative=body.front()=='-';if(negative)body.remove_prefix(1);
        p::require(digits(body)&&!(body.size()>1&&body.front()=='0')&&!(negative&&body=="0"),"invalid integer terminal");
        p::bounded(body.size()<=1235&&body.size()<=b_.limits().bits+1,"integer literal budget");
        return p::Term::number(p::checked_integer(p::Integer(x),b_),type);
    }
    p::Term radix_literal(std::string_view x,const p::Type& type){
        const std::size_t bits_per_digit=x[1]=='b'?1:4;
        auto body=x.substr(2);
        p::require(type.kind()==p::Sort::BitVector&&body.size()*bits_per_digit==type.width(),
                   "bitvector terminal sort or width mismatch");
        p::Integer value(0);
        for(char c:body){
            b_.tick();
            auto digit=std::string_view("0123456789abcdef").find(c);
            if(c>='A'&&c<='F')digit=static_cast<std::size_t>(c-'A'+10);
            p::require(digit<(std::size_t(1)<<bits_per_digit),"invalid bitvector terminal digit");
            value=(value<<bits_per_digit)+p::Integer(static_cast<std::int64_t>(digit));
        }
        return p::Term::number(value,type);
    }
    Production leaf_or_reference(std::string x,const p::Type& type){
        for(const auto& v:inputs_){
            b_.tick();
            if(v.symbol()!=x)continue;
            p::require(v.type()==type,"input terminal sort mismatch");
            return Production::leaf(v);
        }
        if(x=="true"||x=="false"){
            p::require(type==p::Type::boolean(),"boolean terminal sort mismatch");
            return Production::leaf(p::Term::truth(x=="true"));
        }
        auto token=std::string_view(x);
        if(token.substr(0,2)=="#b"||token.substr(0,2)=="#x")
            return Production::leaf(radix_literal(token,type));
        if(digits(token)||(token.front()=='-'&&digits(token.substr(1))))
            return Production::leaf(integer(x,type));
        p::check_name(x);
        return Production::reference(std::move(x));
    }
    Production production(const p::Type& type){
        if(!take('('))return leaf_or_reference(atom(),type);
        auto op=atom();
        if(op=="_"){
            auto token=atom();
            p::require(token.size()>2&&token.substr(0,2)=="bv"&&digits(std::string_view(token).substr(2)),"invalid indexed bitvector terminal");
            auto w=width();expect(')');
            p::require(type.kind()==p::Sort::BitVector&&type.width()==w,"bitvector terminal sort mismatch");
            p::bounded(token.size()<=1237,"bitvector literal digit budget");
            auto v=p::Integer(token.substr(2));p::require(v.bit_length()<=w,"bitvector terminal exceeds width");
            return Production::leaf(p::Term::number(v,type));
        }
        std::vector<std::string> children;
        while(!take(')')){p::require(children.size()<2,"unsupported production arity");children.push_back(atom());}
        if(op=="-"){
            p::require(type.kind()==p::Sort::Int,"integer minus result sort");
            p::require(!children.empty(),"missing minus operand");
            if(children.size()==1&&digits(children.front())){
                const auto& operand=children.front();
                return Production::leaf(integer(operand=="0"?operand:"-"+operand,type));
            }
            const auto operation=children.size()==1?p::Op::Neg:p::Op::Sub;
            return Production::operation(operation,std::move(children));
        }
        static const std::map<std::string,p::Op> ops{{"+",p::Op::Add},{"*",p::Op::Mul},{"succ",p::Op::Succ},
            {"not",p::Op::Not},{"and",p::Op::And},{"or",p::Op::Or},{"=>",p::Op::Imp},{"=",p::Op::Equal},{"<",p::Op::Lt},{"<=",p::Op::Le},
            {"bvnot",p::Op::BvNot},{"bvand",p::Op::BvAnd},{"bvor",p::Op::BvOr},{"bvxor",p::Op::BvXor},{"bvadd",p::Op::Add},{"bvsub",p::Op::Sub},
            {"bvmul",p::Op::Mul},{"bvneg",p::Op::Neg},{"bvshl",p::Op::BvShl},{"bvlshr",p::Op::BvLShr},{"bvult",p::Op::BvUlt},{"bvule",p::Op::BvUle}};
        auto i=ops.find(op);p::require(i!=ops.end(),"unsupported grammar operator");
        // Preserve SMT-LIB's distinct arithmetic and BV operator families.
        // Comparison operators can have a Bool result; operand types are
        // separately checked in CheckedGrammar once every NT is known.
        bool bv=op.size()>=2&&op.substr(0,2)=="bv";
        if(op=="+"||op=="*"||op=="succ"||bv){
            if(op=="bvult"||op=="bvule")p::require(type.kind()==p::Sort::Bool,"BV comparison result sort");
            else p::require(bv==(type.kind()==p::Sort::BitVector),"arithmetic grammar operator sort");
        }
        return Production::operation(i->second,std::move(children));
    }
public:
    GrammarReader(std::string_view text,const std::vector<p::Term>& inputs,p::Limits limits)
        :text_(text),b_(limits),inputs_(inputs){
        p::bounded(text.size()<=limits.bytes,"grammar byte limit");
        p::bounded(inputs.size()<=64,"synthesis input limit");
    }
    std::size_t steps()const noexcept{return b_.used();}
    Grammar parse(){
        Grammar g;expect('(');
        std::size_t prod=0;
        while(!take(')')){
            p::bounded(g.nonterminals.size()<std::min<std::size_t>(128,b_.limits().nodes),"grammar NT limit");expect('(');
            auto n=atom();p::check_name(n);
            auto ty=type();expect('(');std::vector<Production> rules;
            while(!take(')')){
                p::bounded(prod++<b_.limits().nodes,"grammar production limit");
                rules.push_back(production(ty));
            }
            expect(')');if(g.nonterminals.empty())g.start=n;
            g.nonterminals.push_back({std::move(n),std::move(ty),std::move(rules)});
        }
        p::require(!g.nonterminals.empty()&&end(),"empty grammar or trailing source");return g;
    }
};
inline Grammar parse_grammar(std::string_view text,const std::vector<p::Term>& inputs,p::Limits limits={}){
    return GrammarReader(text,inputs,limits).parse();
}
}
