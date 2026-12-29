#pragma once
#include <libproof/LibProof.hpp>
#include <simdette/core/batch.hpp>

namespace henpeck::algorithms::synthesis::simd {
namespace proof=Firestone::proof;
using Domains=std::vector<std::vector<proof::Integer>>;
using Term=proof::Term;
using Op=proof::Op;

// Only normalized, closed-over-inputs, finite first-order formulas qualify.
// Zero means that the scalar evaluator must handle the entire judgment.
inline unsigned width(const proof::Judgment& goal,const std::vector<Term>& inputs,
                      const Domains& domains,proof::Budget& budget){
    if(inputs.size()!=domains.size()||budget.limits().bits<1)return 0;
    unsigned bits=1;
    auto accept=[&](const proof::Type& type){
        if(type.kind()==proof::Sort::Bool)return true;
        if(type.kind()!=proof::Sort::BitVector||type.width()>64||type.width()>budget.limits().bits)return false;
        bits=std::max(bits,static_cast<unsigned>(type.width()));return true;
    };
    for(std::size_t i=0;i<inputs.size();++i){
        if(!accept(inputs[i].type())||domains[i].empty())return 0;
    }
    auto supported=[&](auto&& self,const Term& t)->bool{
        budget.tick();
        if(!accept(t.type()))return false;
        switch(t.op()){
        case Op::Free:return std::find(inputs.begin(),inputs.end(),t)!=inputs.end();
        case Op::Number:case Op::True:case Op::False:return true;
        case Op::Equal:case Op::Imp:case Op::Not:case Op::And:case Op::Or:
        case Op::Add:case Op::Sub:case Op::Mul:case Op::Neg:
        case Op::BvNot:case Op::BvAnd:case Op::BvOr:case Op::BvXor:
        case Op::BvUlt:case Op::BvUle:break;
        default:return false;
        }
        for(const auto& child:t.args())if(!self(self,child))return false;
        return true;
    };
    if(!supported(supported,goal.conclusion))return 0;
    for(const auto& a:goal.assumptions)if(!supported(supported,a))return 0;
    return bits;
}

template<class U> inline U lane(const proof::Integer& n){
    if(n.bit_length()<64)return static_cast<U>(n.to_int64());
    // BigInt's signed conversion cannot represent the top half of BV64.
    return static_cast<U>((n-(proof::Integer(1)<<63)).to_int64())|static_cast<U>(std::uint64_t(1)<<63);
}

template<class U> struct Evaluator {
    using V=simdette::batch<U>;
    std::map<Term,V> inputs;
    proof::Budget& budget;
    V eval(const Term& t){
        budget.tick();
        const V one(U{1});
        switch(t.op()){
        case Op::Free:return inputs.at(t);
        case Op::True:return one;
        case Op::False:return V(U{0});
        case Op::Number:return V(lane<U>(proof::Integer(t.symbol())));
        default:break;
        }
        auto x=eval(t.args()[0]);
        auto y=t.args().size()==2?eval(t.args()[1]):V(U{0});
        // Simdette comparisons return full masks. Boolean terms use 0/1.
        switch(t.op()){
        case Op::Equal:return (x==y)&one;
        case Op::BvUlt:return (x<y)&one;
        case Op::BvUle:return (x<=y)&one;
        case Op::Imp:return (x^one)|y;
        case Op::Not:return x^one;
        case Op::And:case Op::BvAnd:return x&y;
        case Op::Or:case Op::BvOr:return x|y;
        case Op::BvXor:return x^y;
        default:break;
        }
        const auto mask=static_cast<U>(std::numeric_limits<U>::max()>>(sizeof(U)*8-t.type().width()));
        switch(t.op()){
        case Op::Add:return (x+y)&V(mask);
        case Op::Sub:return (x-y)&V(mask);
        case Op::Mul:return (x*y)&V(mask);
        case Op::Neg:return (V(U{0})-x)&V(mask);
        case Op::BvNot:return x^V(mask);
        default:throw proof::Error("unsupported SIMD sampler opcode");
        }
    }
};

// The caller independently rechecks a proposed witness with LibProof.
// A negative search result never establishes validity or exhaustion.
template<class U> inline std::optional<proof::Values> sample(
        const proof::Judgment& goal,const std::vector<Term>& inputs,const Domains& domains,
        std::size_t limit,proof::Budget& b){
    using V=simdette::batch<U>;
    Evaluator<U> evaluator{{},b};
    std::vector<typename V::array_type> columns(inputs.size());
    std::vector<std::size_t> digits(inputs.size());
    bool done=false;
    while(limit&&!done){
        std::size_t count=0;
        while(count<V::width&&count<limit&&!done){
            b.tick();
            for(std::size_t i=0;i<inputs.size();++i){
                b.tick();const auto& n=domains[i][digits[i]];
                const auto& type=inputs[i].type();
                proof::require(n.sign()>=0&&n.bit_length()<=(type.kind()==proof::Sort::Bool?1:type.width()),"invalid SIMD input lane");
                columns[i][count]=lane<U>(n);
            }
            ++count;done=true;
            for(std::size_t i=0;i<digits.size();++i){
                if(++digits[i]<domains[i].size()){done=false;break;}
                digits[i]=0;
            }
        }
        limit-=count;
        for(std::size_t i=0;i<inputs.size();++i)evaluator.inputs.insert_or_assign(inputs[i],V::from_array(columns[i]));
        auto fail=evaluator.eval(goal.conclusion)^V(U{1});
        for(const auto& a:goal.assumptions)fail=fail&evaluator.eval(a);
        auto lanes=fail.array();
        for(std::size_t j=0;j<count;++j)if(lanes[j]){
            proof::Values values;
            for(std::size_t i=0;i<inputs.size();++i)
                values.emplace(inputs[i],proof::Integer(std::to_string(columns[i][j])));
            return values;
        }
    }
    return {};
}
}
