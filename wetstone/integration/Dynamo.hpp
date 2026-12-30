#pragma once
#include "../abstract-interp/TypedInt.hpp"
#include <dynamo/semantic.hpp>
#include <functional>
namespace wetstone::integration::dynamo_adapter {
struct AbstractResult {ai::TypedInt value;bool complete=true;bool may_trap=false;};
// Transfer only within the pure modular expression profile. Unmodeled
// operations have Top and incomplete status, never a speculative constant.
inline AbstractResult analyze(const dynamo::sem::SemExpr& expression,
    const std::map<std::string,ai::TypedInt>& inputs={},std::size_t budget=10000){
    using dynamo::sem::Op;using dynamo::sem::SemExpr;
    using A=ai::TypedInt;
    auto width=[](unsigned w){if(!w||w>64)throw std::invalid_argument("unsupported Dynamo value width");return w;};
    std::function<AbstractResult(const SemExpr&,unsigned)> visit=[&](const SemExpr& e,unsigned depth)->AbstractResult{
        unsigned w=width(e.width);
        if(!budget||depth>128)return {A::top(w),false,true};--budget;
        if(e.op==Op::Const&&e.args.empty())return {A::point(static_cast<std::uint64_t>(e.imm),w),true,false};
        if(e.op==Op::Var&&e.args.empty()){
            auto it=inputs.find(e.name);if(it==inputs.end())return {A::top(w),true,false};
            if(it->second.width!=w)throw std::invalid_argument("Dynamo variable width mismatch");return {it->second,true,false};
        }
        if(e.op==Op::Select&&e.args.size()==3){
            auto c=visit(e.args[0],depth+1);
            if(c.value.is_bottom())return {A::bottom(w),c.complete,c.may_trap};
            if(c.value.range.low==c.value.range.high){
                auto chosen=visit(e.args[c.value.range.low?1:2],depth+1);
                if(chosen.value.width!=w)return {A::top(w),false,true};
                return {chosen.value,c.complete&&chosen.complete,c.may_trap||chosen.may_trap};
            }
            auto yes=visit(e.args[1],depth+1),no=visit(e.args[2],depth+1);
            if(yes.value.width!=w||no.value.width!=w)return {A::top(w),false,true};
            return {yes.value.join(no.value),c.complete&&yes.complete&&no.complete,
                c.may_trap||yes.may_trap||no.may_trap};
        }
        bool complete=true,trap=false;
        std::vector<A> a;for(const auto& child:e.args){auto r=visit(child,depth+1);a.push_back(r.value);complete&=r.complete;trap|=r.may_trap;}
        bool pure=false;
        switch(e.op){
        case Op::Add:case Op::Sub:case Op::Mul:case Op::And:case Op::Or:case Op::Xor:
        case Op::Shl:case Op::LShr:case Op::AShr:case Op::UDiv:case Op::URem:case Op::SDiv:case Op::SRem:
        case Op::Not:case Op::Neg:case Op::Eq:case Op::Ne:case Op::ULT:case Op::ULE:case Op::UGT:case Op::UGE:
        case Op::SLT:case Op::SLE:case Op::SGT:case Op::SGE:case Op::Select:
        case Op::Zext:case Op::Sext:case Op::Trunc:case Op::Bitcast:pure=true;break;
        default:break;
        }
        if(!pure)return {A::top(w),false,true};
        auto arity=e.op==Op::Select?3u:(e.op==Op::Not||e.op==Op::Neg||e.op==Op::Zext||e.op==Op::Sext||e.op==Op::Trunc||e.op==Op::Bitcast)?1u:2u;
        if(a.size()!=arity)return {A::top(w),false,true};
        for(const auto& v:a)if(v.is_bottom())return {A::bottom(w),complete,trap};
        bool all=true;for(const auto& v:a)all&=v.range.low==v.range.high;
        if(all&&complete&&!trap){
            auto concrete=e;concrete.args.clear();
            for(auto v:a)concrete.args.push_back(dynamo::sem::e_const(static_cast<long long>(v.range.low),v.width));
            dynamo::sem::MachineState state;auto v=dynamo::sem::eval(concrete,{},state);
            if(v.defined&&!state.trapped&&!state.budget_exhausted&&!state.width_refused)return {A::point(v.value.bits,w),true,false};
            return {A::top(w),false,true};
        }
        if(a.size()==2&&a[0].width==a[1].width&&w==1){
            auto x=a[0].range,y=a[1].range;ai::BitvectorInterval r=ai::BitvectorInterval::top(1);
            bool comparison=true;
            switch(e.op){
            case Op::Eq:r=x.equal(y);break;case Op::Ne:r=x.not_equal(y);break;
            case Op::ULT:r=x.less(y);break;case Op::ULE:r=x.less_equal(y);break;
            case Op::UGT:r=x.greater(y);break;case Op::UGE:r=x.greater_equal(y);break;
            default:comparison=false;break;
            }
            if(comparison){auto out=A::top(1);out.range=r;out.reduce();return {out,complete,trap};}
        }
        if(a.size()==1&&a[0].width==w){
            if(e.op==Op::Not)return {a[0].bit_not(),complete,trap};
            if(e.op==Op::Neg)return {a[0].neg(),complete,trap};
        }
        if(a.size()==2&&a[0].width==w&&a[1].width==w){
            switch(e.op){
            case Op::Add:return {a[0].add(a[1]),complete,trap};
            case Op::Sub:return {a[0].sub(a[1]),complete,trap};
            case Op::Mul:return {a[0].mul(a[1]),complete,trap};
            case Op::And:return {a[0].bit_and(a[1]),complete,trap};
            case Op::Or:return {a[0].bit_or(a[1]),complete,trap};
            case Op::Xor:return {a[0].bit_xor(a[1]),complete,trap};
            case Op::Shl:return {a[0].shl(a[1]),complete,trap};
            case Op::LShr:return {a[0].shr(a[1]),complete,trap};
            case Op::UDiv:return {a[0].div(a[1]),complete,trap||a[1].range.low==0};
            case Op::URem:return {a[0].modulo(a[1]),complete,trap||a[1].range.low==0};
            default:break;
            }
        }
        return {A::top(w),false,true};
    };
    return visit(expression,0);
}
}
