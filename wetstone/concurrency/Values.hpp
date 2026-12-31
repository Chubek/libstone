#pragma once
#include <bit>
#include <cstdint>
#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <vector>
#include <utility>

namespace wetstone::concurrency::model {
using EventId=std::size_t;
using Word=std::int64_t;
inline std::uint64_t bits(Word v){return std::bit_cast<std::uint64_t>(v);}
inline Word word(std::uint64_t v){return std::bit_cast<Word>(v);}
inline Word narrow(Word v,unsigned width){
    if(!width||width>64)throw std::invalid_argument("invalid atomic width");
    return width==64?v:word(bits(v)&((std::uint64_t{1}<<width)-1));
}
// Expressions are explicit bitvector/evaluation terms, not host C expressions.
// The conditional and short-circuit operators evaluate only the used branch.
// kill_dependency preserves the value but not the consume dependency.
enum class ValueOp {
    Literal, Read, CasSucceeded, TryLockSucceeded, Add, Sub, Mul, And, Or, Xor, Not, Neg,
    Eq, Ne, Ult, Ule, Slt, Sle, Shl, LShr, Select, LogicalAnd, LogicalOr, KillDependency
};
struct ValueExpr {
    ValueOp op=ValueOp::Literal;
    Word literal=0;
    EventId event=0;
    std::vector<ValueExpr> args;
    static ValueExpr constant(Word n){return {ValueOp::Literal,n,0,{}};}
    static ValueExpr read(EventId id){return {ValueOp::Read,0,id,{}};}
    static ValueExpr cas(EventId id){return {ValueOp::CasSucceeded,0,id,{}};}
    static ValueExpr trylock(EventId id){return {ValueOp::TryLockSucceeded,0,id,{}};}
    static ValueExpr unary(ValueOp op,ValueExpr a){return {op,0,0,{std::move(a)}};}
    static ValueExpr binary(ValueOp op,ValueExpr a,ValueExpr b){return {op,0,0,{std::move(a),std::move(b)}};}
    static ValueExpr select(ValueExpr x,ValueExpr y,ValueExpr z){return {ValueOp::Select,0,0,{std::move(x),std::move(y),std::move(z)}};}
};
inline std::size_t arity(ValueOp op){
    switch(op){
    case ValueOp::Literal:case ValueOp::Read:case ValueOp::CasSucceeded:case ValueOp::TryLockSucceeded:return 0;
    case ValueOp::Not:case ValueOp::Neg:case ValueOp::KillDependency:return 1;
    case ValueOp::Select:return 3;
    case ValueOp::Add:case ValueOp::Sub:case ValueOp::Mul:case ValueOp::And:case ValueOp::Or:
    case ValueOp::Xor:case ValueOp::Eq:case ValueOp::Ne:case ValueOp::Ult:case ValueOp::Ule:
    case ValueOp::Slt:case ValueOp::Sle:case ValueOp::Shl:case ValueOp::LShr:
    case ValueOp::LogicalAnd:case ValueOp::LogicalOr:return 2;
    }
    throw std::invalid_argument("invalid value operator");
}
struct Evaluated {
    Word value=0;
    std::set<EventId> causes, carries;
};
using ReadValue=std::function<std::optional<Word>(EventId,ValueOp)>;
inline std::optional<Evaluated> evaluate(const ValueExpr& e,const ReadValue& get){
    if(e.args.size()!=arity(e.op))throw std::invalid_argument("invalid expression arity");
    if(e.op==ValueOp::Literal)return Evaluated{e.literal,{},{}};
    if(e.op==ValueOp::Read||e.op==ValueOp::CasSucceeded||e.op==ValueOp::TryLockSucceeded){
        auto v=get(e.event,e.op);
        if(!v)return {};return Evaluated{*v,{e.event},{e.event}};
    }
    auto a=evaluate(e.args[0],get);if(!a)return {};
    if(e.op==ValueOp::KillDependency){a->carries.clear();return a;}
    if(e.op==ValueOp::Not){a->value=word(~bits(a->value));return a;}
    if(e.op==ValueOp::Neg){a->value=word(0-bits(a->value));return a;}
    if(e.op==ValueOp::Select||e.op==ValueOp::LogicalAnd||e.op==ValueOp::LogicalOr){
        // Control/short-circuit operands are not consume dependencies.
        a->carries.clear();
        if(e.op==ValueOp::LogicalAnd&&!a->value){a->value=0;return a;}
        if(e.op==ValueOp::LogicalOr&&a->value){a->value=1;return a;}
        auto b=evaluate(e.args[e.op==ValueOp::Select&&!a->value?2:1],get);
        if(!b)return {};
        b->causes.insert(a->causes.begin(),a->causes.end());
        if(e.op!=ValueOp::Select)b->value=bool(b->value);
        return b;
    }
    auto b=evaluate(e.args[1],get);if(!b)return {};
    a->causes.insert(b->causes.begin(),b->causes.end());
    a->carries.insert(b->carries.begin(),b->carries.end());
    auto x=bits(a->value),y=bits(b->value);
    switch(e.op){
    case ValueOp::Add:a->value=word(x+y);break;
    case ValueOp::Sub:a->value=word(x-y);break;
    case ValueOp::Mul:a->value=word(x*y);break;
    case ValueOp::And:a->value=word(x&y);break;
    case ValueOp::Or:a->value=word(x|y);break;
    case ValueOp::Xor:a->value=word(x^y);break;
    case ValueOp::Eq:a->value=x==y;break;case ValueOp::Ne:a->value=x!=y;break;
    case ValueOp::Ult:a->value=x<y;break;case ValueOp::Ule:a->value=x<=y;break;
    case ValueOp::Slt:a->value=a->value<b->value;break;case ValueOp::Sle:a->value=a->value<=b->value;break;
    case ValueOp::Shl:a->value=y>=64?0:word(x<<y);break;
    case ValueOp::LShr:a->value=y>=64?0:word(x>>y);break;
    default:throw std::invalid_argument("invalid binary expression");
    }
    return a;
}
}
