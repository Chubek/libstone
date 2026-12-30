#pragma once
#include "Heap.hpp"
#include "SymbolicExec.hpp"
#include <deque>
namespace wetstone::symbolic::memory {
struct ExecutionState {
    Heap memory;
    std::map<ir::ValueId,Value> values;
    std::map<std::string,Pointer> globals;
    ir::BlockId block=ir::invalid_block,predecessor=ir::invalid_block;
    std::map<ir::ValueId,Value> incoming;
    PathCondition constraints;
    std::size_t position=0,steps=0;
    std::optional<Value> returned;
};
struct Failure {ir::BlockId block;std::size_t instruction;Fault fault;PathCondition conditions;bool assertion=false;};
struct Execution {std::vector<ExecutionState> completed;std::vector<Failure> failures;bool complete=true;std::size_t explored=0;};
struct Limits {std::size_t states=100000,steps=1000,allocation_cells=4096,symbolic_allocation_cells=64;};
inline Value read_value(const std::map<ir::ValueId,Value>& env,ir::Operand operand){
    if(operand.is_constant)return Expr::integer(operand.literal);
    return env.at(operand.value);
}
inline Expr integer(const Value& v){
    if(auto p=std::get_if<Expr>(&v))return *p;
    throw std::invalid_argument("pointer used as scalar");
}
inline Pointer pointer(const Value& v){
    if(auto p=std::get_if<Pointer>(&v))return *p;
    auto e=integer(v);if(auto z=evaluate(e);z&&!*z)return {};
    throw std::invalid_argument("scalar used as pointer");
}
inline Pointer shifted(Pointer p,const Expr& delta){
    p.offset=Expr::binary(Kind::Add,std::move(p.offset),delta);return p;
}
// Explicit cell-based heap profile. Alloc(size), Load(ptr[,offset]),
// Store(ptr,value[,offset]), Free(ptr). No C byte ABI or external calls.
// Pointer identity and offset are distinct from scalar integer values.
inline Execution execute(const ir::Function& f,ExecutionState initial={},Solver* solver=nullptr,Limits limits={}){
    ir::verify_ssa(f);Execution out;initial.block=f.entry;initial.position=0;initial.steps=0;
    for(auto p:f.parameters)if(!initial.values.contains(p))initial.values[p]=Expr::variable("arg"+std::to_string(p));
    initial.incoming=initial.values;
    std::deque<ExecutionState> pending;pending.push_back(std::move(initial));
    auto feasible=[&](const PathCondition& path){for(const auto& e:path)if(auto v=evaluate(e);v&&!*v)return false;
        return !solver||solver->check(path).status!=CheckResult::Unsat;};
    auto enqueue=[&](ExecutionState next){
        if(!feasible(next.constraints))return;
        if(pending.size()>=limits.states){out.complete=false;return;}
        pending.push_back(std::move(next));
    };
    auto failure=[&](const ExecutionState& s,Fault fault,bool assertion=false){
        if(feasible(s.constraints))out.failures.push_back({s.block,s.position,fault,s.constraints,assertion});
    };
    while(!pending.empty()){
        if(out.explored>=limits.states){out.complete=false;break;}++out.explored;
        auto s=std::move(pending.front());pending.pop_front();
        if(s.steps>=limits.steps){out.complete=false;continue;}
        if(!feasible(s.constraints))continue;
        const auto& block=f.block(s.block);
        if(s.position>=block.instructions.size()){out.completed.push_back(std::move(s));continue;}
        const auto& i=block.instructions[s.position];using ir::Opcode;
        auto value=[&](std::size_t n){return read_value(s.values,i.arguments.at(n));};
        auto require_result=[&](){if(!i.result)throw std::invalid_argument("missing SSA result");return *i.result;};
        auto advance=[&](ExecutionState next){++next.position;++next.steps;enqueue(std::move(next));};
        auto successor=[&](ExecutionState next,ir::BlockId target){next.predecessor=next.block;next.block=target;next.position=0;next.incoming=next.values;++next.steps;enqueue(std::move(next));};
        try{
            switch(i.opcode){
            case Opcode::Alloc:{
                if(i.arguments.size()!=1)throw std::invalid_argument("bad allocation arity");
                auto size=integer(value(0));auto n=evaluate(size);auto id=require_result();
                if(n){
                    if(*n<=0||static_cast<std::uint64_t>(*n)>limits.allocation_cells){out.complete=false;break;}
                    s.values[id]=s.memory.allocate(static_cast<std::size_t>(*n),limits.allocation_cells);advance(std::move(s));break;
                }
                auto max=std::min({limits.allocation_cells,limits.symbolic_allocation_cells,limits.states,static_cast<std::size_t>(INT64_MAX)});
                for(std::size_t count=1;count<=max;++count){
                    if(pending.size()>=limits.states){out.complete=false;break;}
                    auto next=s;next.constraints.push_back(equal_offset(size,count));
                    if(!feasible(next.constraints))continue;
                    next.values[id]=next.memory.allocate(count,limits.allocation_cells);advance(std::move(next));
                }
                auto invalid=s.constraints,oversize=s.constraints;
                invalid.push_back(Expr::binary(Kind::Le,size,Expr::integer(0)));
                oversize.push_back(Expr::binary(Kind::Gt,size,Expr::integer(static_cast<std::int64_t>(max))));
                if(feasible(invalid)||feasible(oversize))out.complete=false;
                break;
            }
            case Opcode::Load: case Opcode::Store: case Opcode::Free:{
                auto p=pointer(value(0));std::size_t base=i.opcode==Opcode::Store?2:1;
                if(i.opcode!=Opcode::Free&&i.arguments.size()==base+1)p=shifted(p,integer(value(base)));
                else if(i.arguments.size()!=base)throw std::invalid_argument("bad heap operation arity");
                auto branches=i.opcode==Opcode::Free?releases(s.memory,p):locations(s.memory,p);
                for(const auto& l:branches){
                    auto next=s;next.constraints.insert(next.constraints.end(),l.guard.begin(),l.guard.end());
                    if(!feasible(next.constraints))continue;
                    if(l.fault!=Fault::None){failure(next,l.fault);continue;}
                    if(i.opcode==Opcode::Free){if(p.object)next.memory.release(p.object);}
                    else if(i.opcode==Opcode::Store)next.memory.set(p.object,l.index,value(1));
                    else {
                        auto v=next.memory.get(p.object,l.index);if(!v){failure(next,Fault::Uninitialized);continue;}
                        next.values[require_result()]=*v;
                    }
                    advance(std::move(next));
                }break;
            }
            case Opcode::AddressOf:{
                if(!i.arguments.empty())throw std::invalid_argument("bad address-of arity");
                s.values[require_result()]=s.globals.at(i.symbol);advance(std::move(s));break;
            }
            case Opcode::Phi:{
                auto it=std::find(i.phi_predecessors.begin(),i.phi_predecessors.end(),s.predecessor);
                if(it==i.phi_predecessors.end())throw std::invalid_argument("missing phi edge");
                auto n=static_cast<std::size_t>(it-i.phi_predecessors.begin());
                s.values[require_result()]=read_value(s.incoming,i.arguments.at(n));advance(std::move(s));break;
            }
            case Opcode::Copy: case Opcode::Constant:s.values[require_result()]=value(0);advance(std::move(s));break;
            case Opcode::Input:{auto id=require_result();s.values[id]=Expr::variable("input"+std::to_string(id)+"_"+std::to_string(s.steps));advance(std::move(s));break;}
            case Opcode::Assert: case Opcode::Assume:{
                auto cond=as_boolean(integer(value(0)));
                if(i.opcode==Opcode::Assert){auto fail=s;fail.constraints.push_back(logical_not(cond));failure(fail,Fault::None,true);}
                s.constraints.push_back(std::move(cond));advance(std::move(s));break;
            }
            case Opcode::Return:if(!i.arguments.empty())s.returned=value(0);out.completed.push_back(std::move(s));break;
            case Opcode::Jump:{successor(std::move(s),i.targets.at(0));break;}
            case Opcode::Branch:{auto cond=as_boolean(integer(value(0)));auto no=s;
                s.constraints.push_back(cond);no.constraints.push_back(logical_not(cond));
                successor(std::move(s),i.targets.at(0));successor(std::move(no),i.targets.at(1));break;
            }
            case Opcode::Nop:if(i.result)throw std::invalid_argument("unmodeled result");advance(std::move(s));break;
            case Opcode::Add: case Opcode::Sub: case Opcode::Mul: case Opcode::Neg:
            case Opcode::Eq: case Opcode::Ne: case Opcode::Lt: case Opcode::Le: case Opcode::Gt: case Opcode::Ge:{
                auto expected=i.opcode==Opcode::Neg?1u:2u;if(i.arguments.size()!=expected)throw std::invalid_argument("bad arithmetic arity");
                if(expected==2){
                    auto l=value(0),r=value(1);auto a=std::get_if<Pointer>(&l),b=std::get_if<Pointer>(&r);
                    if(a||b){
                        if(i.opcode==Opcode::Eq||i.opcode==Opcode::Ne){
                            auto pa=pointer(l),pb=pointer(r);
                            auto result=pa.object!=pb.object?Expr::boolean(i.opcode==Opcode::Ne):
                               Expr::binary(i.opcode==Opcode::Eq?Kind::Eq:Kind::Ne,pa.offset,pb.offset);
                            s.values[require_result()]=std::move(result);
                        }else if(i.opcode==Opcode::Add&&bool(a)!=bool(b)){
                            s.values[require_result()]=a?shifted(*a,integer(r)):shifted(*b,integer(l));
                        }else if(i.opcode==Opcode::Sub&&a&&!b){
                            s.values[require_result()]=shifted(*a,Expr::unary(Kind::Neg,integer(r)));
                        }else if(i.opcode==Opcode::Sub&&a&&b&&a->object==b->object){
                            s.values[require_result()]=Expr::binary(Kind::Sub,a->offset,b->offset);
                        }else {out.complete=false;break;}
                        advance(std::move(s));break;
                    }
                }
                State old;
                for(const auto& a:i.arguments)if(!a.is_constant)old.values[a.value]=integer(read_value(s.values,a));
                s.values[require_result()]=lift(i,old);advance(std::move(s));break;
            }
            default:out.complete=false;break;
            }
        }catch(const std::invalid_argument&){out.complete=false;}
         catch(const std::out_of_range&){out.complete=false;}
    }return out;
}
struct Safety {bool has_counterexample=false,inconclusive=false;std::size_t obligations=0;};
inline Safety check(const Execution& execution,Solver& solver){
    Safety out;out.inconclusive=!execution.complete;
    for(const auto& f:execution.failures){
        ++out.obligations;auto r=solver.check(f.conditions);
        if(r.status==CheckResult::Sat)out.has_counterexample=true;
        if(r.status==CheckResult::Unknown)out.inconclusive=true;
    }return out;
}
}
