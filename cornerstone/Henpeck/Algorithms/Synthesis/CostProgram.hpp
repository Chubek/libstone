#pragma once
#include "General.hpp"
namespace henpeck::algorithms::synthesis::general {
// A deterministic portable objective language. Features are evaluated over
// expanded candidate syntax. Each expression is checked as a stack program;
// one or more expression results are minimized lexicographically.
enum class CostOp {
    Literal,Nodes,Depth,Occurrences,ConstantOccurrences,Targets,
    Add,Sub,Mul,Div,Mod,Min,Max,Abs,Neg,Less,Equal,Select
};
struct CostInstruction {
    CostOp op;
    p::Integer literal{0};
    // target == all_targets aggregates over every candidate body.
    std::size_t target=64;
    p::Op term_op=p::Op::Free;
    std::string symbol={};
};
using Score=std::vector<p::Integer>;
inline constexpr std::size_t all_targets=64;
struct CostProgram {
    std::vector<std::vector<CostInstruction>> objectives;
    void validate(p::Budget& b)const{
        p::require(!objectives.empty(),"empty cost program");
        p::bounded(objectives.size()<=64,"objective count limit");
        for(const auto& program:objectives){
            std::size_t stack=0;
            p::bounded(program.size()<=b.limits().nodes,"cost program length limit");
            for(const auto& i:program){
                b.tick();const auto op=i.op;
                p::require(static_cast<unsigned>(op)<=static_cast<unsigned>(CostOp::Select),"unknown cost opcode");
                p::require(i.target<=all_targets,"invalid feature target");
                p::require(static_cast<unsigned>(i.term_op)<=static_cast<unsigned>(p::Op::BvUle),"invalid term opcode");
                p::bounded(i.literal.bit_length()<=b.limits().bits,"cost literal limit");
                if(op==CostOp::ConstantOccurrences)p::check_name(i.symbol);
                else p::require(i.symbol.empty(),"unexpected feature symbol");
                if(op!=CostOp::Literal)p::require(i.literal.is_zero(),"unexpected cost literal");
                if(op!=CostOp::Occurrences)p::require(i.term_op==p::Op::Free,"unexpected term opcode");
                if(op==CostOp::Literal||op==CostOp::Targets||op>=CostOp::Add)
                    p::require(i.target==all_targets,"unexpected feature target");
                if(op<=CostOp::Targets){++stack;continue;}
                const std::size_t arity=op==CostOp::Select?3:op==CostOp::Abs||op==CostOp::Neg?1:2;
                p::require(stack>=arity,"cost stack underflow");stack=stack-arity+1;
            }
            p::require(stack==1,"cost program must produce one value");
        }
    }
    Score operator()(const Candidate& candidate,p::Budget& b)const{
        validate(b);
        p::bounded(candidate.size()<=all_targets,"cost target count limit");
        Score score;
        for(const auto& program:objectives){
            std::vector<p::Integer> stack;
            auto pop=[&](){auto x=std::move(stack.back());stack.pop_back();return x;};
            for(const auto& i:program){
                b.tick();p::Integer value(0);
                if(i.op==CostOp::Literal)value=i.literal;
                else if(i.op==CostOp::Targets)value=p::Integer(static_cast<std::int64_t>(candidate.size()));
                else if(i.op<=CostOp::ConstantOccurrences){
                    p::require(i.target==all_targets||i.target<candidate.size(),"cost target index out of range");
                    auto visit=[&](auto&& self,const p::Term& x)->void{
                        b.tick();
                        if(i.op==CostOp::Nodes||(i.op==CostOp::Occurrences&&x.op()==i.term_op)||
                           (i.op==CostOp::ConstantOccurrences&&x.op()==p::Op::Constant&&x.symbol()==i.symbol))
                            value+=p::Integer(1);
                        for(const auto& a:x.args())self(self,a);
                    };
                    for(std::size_t j=0;j<candidate.size();++j){
                        if(i.target!=all_targets&&i.target!=j)continue;
                        const auto& x=candidate[j];
                        if(i.op==CostOp::Depth){b.tick();value=std::max(value,p::Integer(static_cast<std::int64_t>(x.depth())));}
                        else visit(visit,x);
                    }
                }else if(i.op==CostOp::Abs||i.op==CostOp::Neg){
                    auto x=pop();value=i.op==CostOp::Neg||x.sign()<0?-x:x;
                }else if(i.op==CostOp::Select){
                    auto no=pop(),yes=pop(),cond=pop();value=cond.is_zero()?no:yes;
                }else{
                    auto y=pop(),x=pop();
                    switch(i.op){
                    case CostOp::Add:value=x+y;break;
                    case CostOp::Sub:value=x-y;break;
                    case CostOp::Mul:
                        p::bounded(x.bit_length()+y.bit_length()<=b.limits().bits+1,"cost multiplication bit limit");
                        value=x*y;break;
                    case CostOp::Div:case CostOp::Mod:
                        p::require(!y.is_zero(),"zero cost divisor");
                        value=i.op==CostOp::Div?x/y:x%y;break;
                    case CostOp::Min:value=std::min(x,y);break;
                    case CostOp::Max:value=std::max(x,y);break;
                    case CostOp::Less:value=p::Integer(x<y);break;
                    case CostOp::Equal:value=p::Integer(x==y);break;
                    default:throw p::Error("unknown cost opcode");
                    }
                }
                stack.push_back(p::checked_integer(value,b));
            }
            score.push_back(std::move(stack.back()));
        }
        return score;
    }
};
inline std::string serialize_cost(const CostProgram& cost,p::Limits limits={}){
    p::Budget b(limits);cost.validate(b);
    std::string out="HCP1;";p::wire::num(out,cost.objectives.size());
    for(const auto& program:cost.objectives){
        p::wire::num(out,program.size());
        for(const auto& i:program){
            p::wire::num(out,static_cast<unsigned>(i.op));p::field(out,i.literal.to_string());
            p::wire::num(out,i.target);p::wire::num(out,static_cast<unsigned>(i.term_op));p::field(out,i.symbol);
            p::wire::check_size(out,limits);
        }
    }
    return out;
}
inline CostProgram deserialize_cost(std::string_view bytes,p::Limits limits={}){
    p::bounded(bytes.size()<=limits.bytes,"cost program byte limit");
    p::require(bytes.substr(0,5)=="HCP1;","invalid cost program magic");
    p::Budget b(limits);p::wire::Reader r(bytes.substr(5),b);CostProgram cost;
    const auto count=r.count();p::bounded(count<=64,"objective count limit");
    for(std::size_t j=0;j<count;++j){
        std::vector<CostInstruction> program;
        auto n=r.count();for(std::size_t i=0;i<n;++i){
            auto op=r.number(';');p::require(op<=static_cast<unsigned>(CostOp::Select),"invalid cost opcode");
            auto literal=p::wire::integer(r.take(),b);auto target=r.number(';'),term_op=r.number(';');
            p::require(term_op<=static_cast<unsigned>(p::Op::BvUle),"invalid term opcode");
            program.push_back({static_cast<CostOp>(op),std::move(literal),target,static_cast<p::Op>(term_op),r.str()});
        }
        cost.objectives.push_back(std::move(program));
    }
    r.end();cost.validate(b);p::require(serialize_cost(cost,limits)==bytes,"noncanonical cost program");return cost;
}
}
