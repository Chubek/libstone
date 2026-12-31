#pragma once
#include "model.hpp"
#include <dynamo/semantic.hpp>

namespace p8code {
namespace ds = dynamo::sem;
enum class Overflow : Id { checked, wrap, sat };
enum class Predicate : Id { eq, ne, lt, le, gt, ge };
inline Overflow overflow(Id m) { require(m<=2,"bad overflow mode"); return static_cast<Overflow>(m); }
inline ds::Op predicate(Id p,bool s) {
    switch(static_cast<Predicate>(p)) {
    case Predicate::eq:return ds::Op::Eq; case Predicate::ne:return ds::Op::Ne;
    case Predicate::lt:return s?ds::Op::SLT:ds::Op::ULT; case Predicate::le:return s?ds::Op::SLE:ds::Op::ULE;
    case Predicate::gt:return s?ds::Op::SGT:ds::Op::UGT; case Predicate::ge:return s?ds::Op::SGE:ds::Op::UGE;
    } throw Error("bad predicate");
}
inline ds::Op numeric_op(Opcode op,bool sign,Id selector=0) {
    using O=Opcode; using D=ds::Op;
    switch(op) {
    case O::ADD:return D::Add; case O::SUB:return D::Sub; case O::MUL:return D::Mul;
    case O::DIV:return sign?D::SDiv:D::UDiv; case O::REM:return sign?D::SRem:D::URem;
    case O::NEG:return D::Neg; case O::BAND:return D::And; case O::BOR:return D::Or;
    case O::BXOR:return D::Xor; case O::BNOT:return D::Not; case O::SHL:return D::Shl;
    case O::SHR:require(selector<=1,"bad shift kind"); return selector?D::AShr:D::LShr;
    case O::CMP:return predicate(selector,sign);
    default:throw Error("not a Dynamo numeric operation");
    }
}
inline void numeric_type(const Type& t,bool allow_bool=false) {
    require((integer(t)&&(t.arg==8||t.arg==16||t.arg==32||t.arg==64))||
            (allow_bool&&t.kind==Kind::boolean&&t.arg==1),"invalid numeric type");
}
inline ds::OperationDecl declaration(Opcode op,const Type& t,Id selector=0) {
    numeric_type(t,op==Opcode::CMP);
    auto operation=numeric_op(op,t.kind==Kind::sint,selector);
    bool unary=op==Opcode::NEG || op==Opcode::BNOT;
    ds::OperationDecl d;
    d.name=std::string(lookup(op)->name)+"_"+(t.kind==Kind::sint?"i":"u")+
        std::to_string(t.arg)+"_"+std::to_string(selector);
    d.representation="stack"; auto ty=ds::t_int(t.arg);
    d.operands={{"a",ty}};
    if(!unary)d.operands.push_back({"b",ty});
    d.results={{"r",op==Opcode::CMP?ds::t_bool():ty}};
    auto a=ds::e_var("a",t.arg),b=ds::e_var("b",t.arg);
    d.semantics=unary?ds::e_unary(operation,a):
        op==Opcode::CMP?ds::e_cmp(operation,a,b):ds::e_bin(operation,a,b);
    d.effects.add(ds::Effect::Pure);
    if(op==Opcode::DIV||op==Opcode::REM)d.effects.add(ds::Effect::MayTrap);
    return d;
}
// The declaration describes the modular *kernel*, not a checked P8 operation.
// P8's range guard below must not be optimized away by Dynamo.
inline ds::SemanticModel dynamo_model() {
    ds::SemanticModel model("P8Code.modular-kernels");
    for(auto t:builtin_types()) {
        if(!integer(t)) continue;
        for(auto o:{Opcode::ADD,Opcode::SUB,Opcode::MUL,Opcode::DIV,Opcode::REM,
                    Opcode::NEG,Opcode::BAND,Opcode::BOR,Opcode::BXOR,Opcode::BNOT,Opcode::SHL})
            model.add_operation(declaration(o,t));
        for(Id p=0;p<6;++p)model.add_operation(declaration(Opcode::CMP,t,p));
        for(Id p=0;p<2;++p)model.add_operation(declaration(Opcode::SHR,t,p));
    }
    model.add_operation(declaration(Opcode::CMP,builtin_types()[boolean],0));
    model.add_operation(declaration(Opcode::CMP,builtin_types()[boolean],1));
    require(model.validate().ok(),"Dynamo semantic declaration invalid");
    return model;
}
inline Word evaluate(Opcode op,const Type& t,Word a,Word b=0,Id selector=0) {
    numeric_type(t,op==Opcode::CMP);
    if(op==Opcode::SHR)require(selector<=1,"bad shift kind");
    if(op==Opcode::DIV)overflow(selector);
    const auto w=t.arg, signbit=w-1;
    const auto m=mask(w), high=Word{1}<<signbit;
    const bool sign=t.kind==Kind::sint;
    a&=m;
    // Shift counts are u32, not truncated to the value width.
    if(op==Opcode::SHL||op==Opcode::SHR) {
        require(b<=std::numeric_limits<std::uint32_t>::max(),"shift count out of range");
        if(b>=w) return op==Opcode::SHR&&selector==1&&(a&high)?m:0;
    }
    b&=m;
    if(op==Opcode::DIV||op==Opcode::REM) {
        require(b!=0,"division by zero");
        require(!(sign&&a==high&&b==m),"signed division overflow");
    }
    // Compute wrap kernel with Dynamo's canonical bitvector interpretation.
    auto d=declaration(op,t,(op==Opcode::CMP||op==Opcode::SHR)?selector:0);
    ds::MachineState st;
    auto r=ds::eval(d.semantics,{{"a",{a,w}},{"b",{b,w}}},st);
    require(r.defined&&!st.trapped&&!st.width_refused,"Dynamo numeric evaluation failed");
    Word result=r.value.bits;
    if(op!=Opcode::ADD&&op!=Opcode::SUB&&op!=Opcode::MUL&&op!=Opcode::NEG) return result;
    auto mode=overflow(selector);
    if(mode==Overflow::wrap)return result;
    bool bad=false, low=false;
    const bool na=(a&high)!=0, nb=(b&high)!=0, nr=(result&high)!=0;
    if(sign) {
        switch(op) {
        case Opcode::ADD:bad=na==nb&&nr!=na;low=na;break;
        case Opcode::SUB:bad=na!=nb&&nr!=na;low=na;break;
        case Opcode::NEG:bad=a==high;break;
        case Opcode::MUL:{
            const Word aa=na?(-a&m):a,bb=nb?(-b&m):b;
            low=na!=nb;const Word limit=low?high:high-1;
            bad=bb&&aa>limit/bb;break;
        }
        default:break;
        }
    } else {
        switch(op) {
        case Opcode::ADD:bad=a>m-b;break;
        case Opcode::SUB:bad=a<b;low=true;break;
        case Opcode::MUL:bad=b&&a>m/b;break;
        case Opcode::NEG:bad=a!=0;low=true;break;
        default:break;
        }
    }
    if(!bad)return result;
    require(mode==Overflow::sat,"checked integer overflow");
    return sign?(low?high:high-1):(low?0:m);
}
inline Word convert(const Type& from,const Type& to,Word a,Id mode) {
    numeric_type(from);numeric_type(to);
    auto p=overflow(mode); auto sw=from.arg,dw=to.arg;
    a&=mask(sw);
    bool negative=from.kind==Kind::sint && (a&(Word{1}<<(sw-1)));
    Word magnitude=negative?(-a&mask(sw)):a;
    Word lim=to.kind==Kind::sint?(Word{1}<<(dw-1))-(negative?0:1):mask(dw);
    bool below=negative&&to.kind!=Kind::sint;
    bool bad=below||magnitude>lim;
    if(bad&&p!=Overflow::wrap) {
        require(p==Overflow::sat,"checked conversion overflow");
        if(below)return 0;
        return negative?(Word{1}<<(dw-1)):lim;
    }
    ds::Op op=dw<sw?ds::Op::Trunc:negative?ds::Op::Sext:ds::Op::Zext;
    if(dw==sw)return a;
    ds::MachineState state;
    auto r=ds::eval(ds::e_conv(op,dw,ds::e_var("a",sw)),{{"a",{a,sw}}},state);
    require(r.defined,"Dynamo conversion failed");return r.value.bits;
}
} // namespace p8code
