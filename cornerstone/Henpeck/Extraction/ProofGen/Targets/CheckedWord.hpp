#pragma once
#include "MLVM.hpp"
// Proof-carrying textual C11/C++17 subset: parse actual emitted source to
// a symbolic BV64 term, then independently check the source equality.
namespace Henpeck::proofgen {
namespace checked_word {
namespace p=Firestone::proof;
using WordFunction=word_target::WordFunction;
struct Artifact {std::string code,evidence;};
inline std::string preamble(bool cpp,std::size_t arity,bool use_formals=true){
    std::string out="#include <stdint.h>\n#include <limits.h>\n";
    out+=cpp?"static_assert":"_Static_assert";
    out+="(CHAR_BIT == 8 && sizeof(uint64_t) == 8 && UINT_MAX <= UINT64_MAX";
    if(use_formals)out+=" && INT_MAX < UINT64_MAX";
    out+=", \"ProofGen BV64 ABI\");\n";
    out+=cpp?"extern \"C\" uint64_t proofgen_entry(":"uint64_t proofgen_entry(";
    if(!arity&&!cpp)out+="void";
    for(std::size_t i=0;i<arity;++i){if(i)out+=", ";out+="uint64_t a"+std::to_string(i);}
    out+=") {\n";
    if(use_formals) {
        for(std::size_t i=0;i<arity;++i)out+="  (void)a"+std::to_string(i)+";\n";
    }
    return out+"  return ";
}
inline std::string emit_expr(const p::Term& t,Budget& b,std::size_t d=0){
    b.tick();b.depth(d);
    if(t.op()==p::Op::Number)return "UINT64_C("+t.symbol()+")";
    if(t.op()==p::Op::Free)return t.symbol();
    if(t.op()==p::Op::Neg||t.op()==p::Op::BvNot)return "( "+std::string(t.op()==p::Op::Neg?"-":"~")+" "+emit_expr(t.args()[0],b,d+1)+" )";
    static const std::map<p::Op,std::string> ops{{p::Op::Add,"+"},{p::Op::Sub,"-"},{p::Op::Mul,"*"},
        {p::Op::BvAnd,"&"},{p::Op::BvOr,"|"},{p::Op::BvXor,"^"},{p::Op::BvShl,"<<"},{p::Op::BvLShr,">>"}};
    auto it=ops.find(t.op());require(it!=ops.end()&&t.args().size()==2,"unsupported checked word source operator");
    auto a=emit_expr(t.args()[0],b,d+1),c=emit_expr(t.args()[1],b,d+1);
    bounded(a.size()+c.size()+16<=b.limits().bytes,"word source byte limit");
    return "( "+a+" "+it->second+" "+c+" )";
}
// The independent parser never executes a C or C++ compiler. Its grammar
// deliberately accepts only unsigned fixed-width expressions with fully
// parenthesized operators, known formals and canonical UINT64_C literals.
class Parser {
    std::string_view code_;
    std::size_t at_{};
    const WordFunction& word_;
    Budget budget_;
    void ws(){while(at_<code_.size()&&(code_[at_]==' '||code_[at_]=='\n'||code_[at_]=='\r'||code_[at_]=='\t'))++at_;}
    bool match(std::string_view piece){ws();if(code_.substr(at_,piece.size())==piece){at_+=piece.size();return true;}return false;}
    void expect(std::string_view piece){require(match(piece),"checked word source: syntax mismatch");}
    bool first(char ch){ws();return at_<code_.size()&&code_[at_]==ch;}
    std::string digits(){auto begin=at_;while(at_<code_.size()&&code_[at_]>='0'&&code_[at_]<='9')++at_;
        auto value=code_.substr(begin,at_-begin);require(!value.empty()&&(value.size()==1||value.front()!='0'),"noncanonical word constant/index");
        bounded(value.size()<=20,"word constant length");return std::string(value);}
    p::Term expr(std::size_t depth){
        budget_.tick();budget_.depth(depth);bounded(depth<=512,"checked word expression depth");
        if(match("UINT64_C(")){ws();auto n=digits();expect(")");return p::Term::number(literal(n,bv64_type(),budget_.limits()),word_target::x86::word());}
        if(match("a")){
            auto n=digits();auto idx=Integer(n);bounded(idx<Integer(static_cast<std::int64_t>(word_.formals.size())),"unknown word formal");return word_.formals[static_cast<std::size_t>(idx.to_int64())];
        }
        expect("(");
        if(first('-')||first('~')){
            auto op=match("-")?p::Op::Neg:p::Op::BvNot;
            if(op==p::Op::BvNot)expect("~");
            auto x=expr(depth+1);expect(")");return p::unary(op,x);
        }
        auto x=expr(depth+1);p::Op op;
        // Longer tokens precede single-character operators.
        if(match("<<"))op=p::Op::BvShl;else if(match(">>"))op=p::Op::BvLShr;
        else if(match("+"))op=p::Op::Add;else if(match("-"))op=p::Op::Sub;else if(match("*"))op=p::Op::Mul;
        else if(match("&"))op=p::Op::BvAnd;else if(match("|"))op=p::Op::BvOr;else if(match("^"))op=p::Op::BvXor;
        else throw Error("unsupported checked word source operator");
        auto y=expr(depth+1);expect(")");
        if(op==p::Op::BvShl||op==p::Op::BvLShr)
            require(y.op()==p::Op::Number&&Integer(y.symbol())<Integer(64),"C shift count must be literal and below 64");
        return p::binary(op,x,y);
    }
public:
    Parser(std::string_view code,const WordFunction& word,bool cpp,Limits l):code_(code),word_(word),budget_(l){
        bounded(code.size()<=l.bytes,"word source byte limit");
        auto head=preamble(cpp,word.formals.size());
        // Previously emitted artifacts omit the no-op parameter uses.
        if(code.substr(0,head.size())!=head)head=preamble(cpp,word.formals.size(),false);
        require(code.substr(0,head.size())==head,"checked word preamble/ABI mismatch");at_=head.size();
    }
    p::Term parse(){auto result=expr(0);expect(";");expect("}");ws();require(at_==code_.size(),"trailing checked word source");return result;}
};
inline std::string evidence(std::string_view code,std::string_view certificate,Limits l){
    wire_detail::Writer w("HPCW1;",l);w.field(code);w.field(certificate);return w.take();
}
inline Artifact emit(const Program& p_ir,bool cpp=false,Limits l={}){
    auto word=word_target::Lower(p_ir,l).run();Budget b(l);
    auto code=preamble(cpp,word.formals.size())+emit_expr(word.body,b)+";\n}\n";
    bounded(code.size()<=l.bytes,"checked word source byte limit");
    auto model=Parser(code,word,cpp,l).parse();p::Theory theory;
    auto cert=p::certificate(theory,{{p::Rule::Convert,{}, {word.body,model}}},0,{{},p::equal(word.body,model)},l);
    require(p::Kernel().check(theory,cert,{},l).diagnostic.status==p::Status::Checked,"word source equality not checked");
    return {code,evidence(code,p::serialize(cert,l),l)};
}
inline bool replay(const Program& p_ir,const Artifact& a,bool cpp=false,Limits l={}){
    try{
        auto word=word_target::Lower(p_ir,l).run();auto model=Parser(a.code,word,cpp,l).parse();
        wire_detail::Reader r(a.evidence,"HPCW1;",l);
        auto code=r.field(),certificate=r.field();r.end();
        require(code==a.code&&evidence(code,certificate,l)==a.evidence,"word artifact identity mismatch");
        auto cert=p::deserialize(certificate,l);p::Theory theory;
        require(cert.claim==p::Judgment{{},p::equal(word.body,model)},"word source proof is not exact");
        require(p::serialize(cert,l)==certificate,"noncanonical word proof");
        return p::Kernel().check(theory,cert,{},l).diagnostic.status==p::Status::Checked;
    }catch(const std::exception&){return false;}
}
}
}
