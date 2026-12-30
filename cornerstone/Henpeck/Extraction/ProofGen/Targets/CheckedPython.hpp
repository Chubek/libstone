#pragma once
#include "CheckedWord.hpp"

namespace Henpeck::proofgen::checked_python {
namespace p=Firestone::proof;
using Artifact=checked_word::Artifact;
using WordFunction=word_target::WordFunction;
inline std::string header(std::size_t arity){
    std::string out="def _hp_w(x):\n    return x & 18446744073709551615\n\ndef proofgen_entry(";
    for(std::size_t i=0;i<arity;++i){if(i)out+=", ";out+="a"+std::to_string(i);}
    out+="):\n";
    for(std::size_t i=0;i<arity;++i){auto n="a"+std::to_string(i);out+="    if type("+n+") is not int or not 0 <= "+n+" <= 18446744073709551615:\n        raise ValueError('expected BV64')\n";}
    return out+"    return ";
}
inline std::string expression(const p::Term& t,Budget& b,std::size_t d=0){
    b.tick();b.depth(d);
    if(t.op()==p::Op::Free||t.op()==p::Op::Number)return t.symbol();
    if(t.op()==p::Op::Neg||t.op()==p::Op::BvNot)return "_hp_w("+std::string(t.op()==p::Op::Neg?"-":"~")+expression(t.args()[0],b,d+1)+")";
    static const std::map<p::Op,std::string> ops{{p::Op::Add,"+"},{p::Op::Sub,"-"},{p::Op::Mul,"*"},{p::Op::BvAnd,"&"},{p::Op::BvOr,"|"},{p::Op::BvXor,"^"},{p::Op::BvShl,"<<"},{p::Op::BvLShr,">>"}};
    auto op=ops.find(t.op());require(op!=ops.end()&&t.args().size()==2,"unsupported Python word operator");
    auto a=expression(t.args()[0],b,d+1),c=expression(t.args()[1],b,d+1);
    bounded(a.size()+c.size()+16<=b.limits().bytes,"Python word expression byte limit");
    return "_hp_w("+a+" "+op->second+" "+c+")";
}
// Decodes the exact textual grammar, including the mask around every
// arithmetic result. No eval(), Python compiler, or emitted-source equality
// is used as a substitute for an independent semantic check.
class Parser {
    std::string_view code_;
    const WordFunction& word_;
    Budget budget_;
    std::size_t at_=0;
    bool take(std::string_view token){budget_.tick();if(code_.substr(at_,token.size())==token){at_+=token.size();return true;}return false;}
    void expect(std::string_view token){require(take(token),"invalid checked Python word syntax");}
    std::string digits(){auto start=at_;while(at_<code_.size()&&code_[at_]>='0'&&code_[at_]<='9'){budget_.tick();++at_;}
        auto n=code_.substr(start,at_-start);require(!n.empty()&&(n.size()==1||n.front()!='0'),"invalid Python word numeral");bounded(n.size()<=20,"Python word numeral length");return std::string(n);}
    p::Term parse_expr(std::size_t depth){
        budget_.tick();budget_.depth(depth);bounded(depth<=512,"Python word parse depth");
        if(take("a")){auto n=Integer(digits());require(n<Integer(std::to_string(word_.formals.size())),"unknown Python formal");return word_.formals[static_cast<std::size_t>(n.to_int64())];}
        if(!take("_hp_w("))return p::Term::number(literal(digits(),bv64_type(),budget_.limits()),word_target::x86::word());
        if(take("-")||take("~")){auto op=code_[at_-1]=='-'?p::Op::Neg:p::Op::BvNot;auto x=parse_expr(depth+1);expect(")");return p::unary(op,x);}
        auto a=parse_expr(depth+1);p::Op op;
        if(take(" << "))op=p::Op::BvShl;else if(take(" >> "))op=p::Op::BvLShr;else if(take(" + "))op=p::Op::Add;
        else if(take(" - "))op=p::Op::Sub;else if(take(" * "))op=p::Op::Mul;else if(take(" & "))op=p::Op::BvAnd;
        else if(take(" | "))op=p::Op::BvOr;else if(take(" ^ "))op=p::Op::BvXor;else throw Error("unsupported checked Python word operator");
        auto b=parse_expr(depth+1);expect(")");
        if(op==p::Op::BvShl||op==p::Op::BvLShr)require(b.op()==p::Op::Number&&Integer(b.symbol())<Integer(64),"Python word shift requires literal count 0..63");
        return p::binary(op,a,b);
    }
public:
    Parser(std::string_view source,const WordFunction& word,Limits l):code_(source),word_(word),budget_(l){bounded(source.size()<=l.bytes,"Python word source byte limit");expect(header(word.formals.size()));}
    p::Term parse(){auto result=parse_expr(0);expect("\n");require(at_==code_.size(),"trailing Python word source");return result;}
};
inline Artifact emit(const Program& program,Limits l={}){
    auto word=word_target::Lower(program,l).run();Budget b(l);auto code=header(word.formals.size())+expression(word.body,b)+"\n";
    auto model=Parser(code,word,l).parse();p::Theory theory;
    auto cert=p::certificate(theory,{{p::Rule::Convert,{}, {word.body,model}}},0,{{},p::equal(word.body,model)},l);
    require(p::Kernel().check(theory,cert,{},l).diagnostic.status==p::Status::Checked,"Python word equality not checked");
    wire_detail::Writer w("HPPY1;",l);w.field(code);w.field(p::serialize(cert,l));return {std::move(code),w.take()};
}
inline bool replay(const Program& program,const Artifact& a,Limits l={}){
    try{auto word=word_target::Lower(program,l).run();auto model=Parser(a.code,word,l).parse();
        wire_detail::Reader r(a.evidence,"HPPY1;",l);require(r.field()==a.code,"Python word artifact identity mismatch");auto bytes=r.field();r.end();
        auto cert=p::deserialize(bytes,l);p::Theory theory;
        require(cert.claim==p::Judgment{{},p::equal(word.body,model)}&&p::serialize(cert,l)==bytes,"Python word proof not exact");
        return p::Kernel().check(theory,cert,{},l).diagnostic.status==p::Status::Checked;
    }catch(const std::exception&){return false;}
}
}
