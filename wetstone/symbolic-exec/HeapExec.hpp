#pragma once
#include "Heap.hpp"
#include "SymbolicExec.hpp"
#include <deque>
#include <string_view>
#include <functional>
#include <sstream>
#include <iomanip>
namespace wetstone::symbolic::memory {
struct CallFrame {
    std::string function;
    ir::BlockId block,predecessor;
    std::size_t position;
    std::optional<ir::ValueId> result;
    std::map<ir::ValueId,Value> values,incoming;
};
struct ExecutionState {
    Heap memory;
    std::map<ir::ValueId,Value> values;
    std::map<std::string,Pointer> globals;
    ir::BlockId block=ir::invalid_block,predecessor=ir::invalid_block;
    std::map<ir::ValueId,Value> incoming;
    PathCondition constraints;
    std::size_t position=0,steps=0;
    std::optional<Value> returned;
    std::string function;
    std::vector<CallFrame> calls;
};
struct Failure {ir::BlockId block;std::size_t instruction;Fault fault;PathCondition conditions;bool assertion=false;std::string function;};
struct Execution {std::vector<ExecutionState> completed;std::vector<Failure> failures;bool complete=true;std::size_t explored=0,subsumed=0;};
struct Limits {
    std::size_t states=100000,steps=1000;
    // Zero disables the optional extent caps. Sparse allocations do not
    // consume memory proportional to either a concrete or symbolic extent.
    std::size_t allocation_cells=0,symbolic_allocation_cells=0;
    bool allocation_may_fail=false;
    std::size_t call_depth=0; // zero means the instruction/state budgets control recursion
    bool memoize_states=true; // safety reachability, not exhaustive trace enumeration
};
// An exact semantic-state key. Unlike a formatted SMT term or a hash, this
// encodes every field and escaped symbol, pointer, heap write,
// activation record, and normalized path conjunct. Steps do not affect
// semantics; repeated states in breadth-first order have no more budget
// than their first occurrence. Fresh inputs remain unconstrained.
inline std::string state_key(const ExecutionState& state){
    std::ostringstream s;
    std::function<void(const Expr&)> expression=[&](const Expr& e){
        s<<static_cast<unsigned>(e.kind)<<' '<<static_cast<unsigned>(e.sort)<<' '
         <<e.literal<<' '<<std::quoted(e.symbol)<<' '<<bool(e.lhs)<<' '<<bool(e.rhs)<<' ';
        if(e.lhs)expression(*e.lhs);if(e.rhs)expression(*e.rhs);
    };
    auto pointer=[&](const Pointer& p){s<<p.object<<' ';expression(p.offset);};
    auto value=[&](const Value& v){
        if(auto e=std::get_if<Expr>(&v)){s<<"E ";expression(*e);}
        else{s<<"P ";pointer(std::get<Pointer>(v));}
    };
    auto env=[&](const auto& values){
        s<<values.size()<<' ';for(const auto& [id,v]:values){s<<id<<' ';value(v);}
    };
    s<<std::quoted(state.function)<<' '<<state.block<<' '<<state.predecessor<<' '<<state.position<<' ';
    env(state.values);env(state.incoming);
    s<<state.globals.size()<<' ';for(const auto& [name,p]:state.globals){s<<std::quoted(name)<<' ';pointer(p);}
    s<<state.memory.next_id()<<' '<<state.memory.objects().size()<<' ';
    for(const auto& [id,o]:state.memory.objects()){
        s<<id<<' '<<o.live<<' '<<o.releasable<<' ';expression(o.extent);s<<o.writes.size()<<' ';
        for(const auto& w:o.writes){expression(w.index);value(w.value);}
    }
    s<<state.calls.size()<<' ';for(const auto& f:state.calls){
        s<<std::quoted(f.function)<<' '<<f.block<<' '<<f.predecessor<<' '<<f.position<<' '
         <<bool(f.result)<<' '<<f.result.value_or(0)<<' ';env(f.values);env(f.incoming);
    }
    // Normalize only conjunction order, duplicates, and ground truths.
    // No approximate subsumption or unchecked solver result participates.
    std::set<std::string> conjuncts;
    auto prefix=s.str();s.str("");s.clear();
    for(const auto& e:state.constraints){
        if(auto v=evaluate(e);v&&*v)continue;
        expression(e);conjuncts.insert(s.str());s.str("");s.clear();
    }
    s<<prefix<<conjuncts.size()<<' ';
    for(const auto& c:conjuncts)s<<c.size()<<':'<<c;
    return s.str();
}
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
    if(auto d=evaluate(delta);d&&!*d)return p;
    if(auto d=evaluate(p.offset);d&&!*d)p.offset=delta;
    else p.offset=Expr::binary(Kind::Add,std::move(p.offset),delta);
    return p;
}
// Explicit cell-based heap profile. Alloc(size), Load(ptr[,offset]),
// Store(ptr,value[,offset]), Free(ptr). Direct calls share the heap and
// path formula; external calls remain unsupported. No C byte ABI.
// Pointer identity and offset are distinct from scalar integer values.
using Functions=std::map<std::string,ir::Function>;
inline Execution execute(const ir::Function& f,ExecutionState initial={},Solver* solver=nullptr,Limits limits={},
                         const Functions* functions=nullptr){
    ir::verify_ssa(f);Execution out;initial.block=f.entry;initial.position=0;initial.steps=0;
    initial.function=f.name;initial.predecessor=ir::invalid_block;initial.calls.clear();initial.returned.reset();
    if(functions)for(const auto& [name,body]:*functions){
        if(name!=body.name)throw std::invalid_argument("function registry name mismatch");
        ir::verify_ssa(body);
    }
    auto function=[&](const std::string& name)->const ir::Function*{
        if(name==f.name)return &f;
        if(!functions)return nullptr;
        auto it=functions->find(name);return it==functions->end()?nullptr:&it->second;
    };
    // Inputs are fresh even if the caller supplied expressions with names
    // such as arg0 or input1_0. Do not accidentally constrain a new input.
    std::set<std::string> symbols;
    std::function<void(const Expr&)> collect=[&](const Expr& e){
        if(e.kind==Kind::Variable)symbols.insert(e.symbol);
        if(e.lhs)collect(*e.lhs);if(e.rhs)collect(*e.rhs);
    };
    auto collect_value=[&](const Value& v){
        if(auto e=std::get_if<Expr>(&v))collect(*e);else collect(std::get<Pointer>(v).offset);
    };
    for(const auto& [id,v]:initial.values)collect_value(v);
    for(const auto& [name,p]:initial.globals)collect(p.offset);
    for(const auto& e:initial.constraints)collect(e);
    for(const auto& [id,o]:initial.memory.objects()){
        collect(o.extent);for(const auto& w:o.writes){collect(w.index);collect_value(w.value);}
    }
    auto fresh=[&](std::string name){
        while(!symbols.insert(name).second)name+="_";
        return Expr::variable(std::move(name));
    };
    for(auto p:f.parameters)if(!initial.values.contains(p))initial.values[p]=fresh("arg"+std::to_string(p));
    initial.incoming=initial.values;
    for(const auto& [name,p]:initial.globals)if(p.object&&initial.memory.lookup(p.object))
        initial.memory.mark_global(p.object);
    std::set<std::string> seen_entries;
    if(limits.memoize_states)seen_entries.insert(state_key(initial));
    std::deque<ExecutionState> pending;pending.push_back(std::move(initial));
    auto feasible=[&](const PathCondition& path){for(const auto& e:path)if(auto v=evaluate(e);v&&!*v)return false;
        return !solver||solver->check(path).status!=CheckResult::Unsat;};
    auto enqueue=[&](ExecutionState next){
        if(!feasible(next.constraints))return;
        std::optional<std::string> key;
        if(limits.memoize_states&&next.position==0){
            key=state_key(next);
            if(seen_entries.contains(*key)){++out.subsumed;return;}
        }
        if(pending.size()>=limits.states){out.complete=false;return;}
        if(key)seen_entries.insert(std::move(*key));
        pending.push_back(std::move(next));
    };
    auto failure=[&](const ExecutionState& s,Fault fault,bool assertion=false){
        if(feasible(s.constraints))out.failures.push_back({s.block,s.position,fault,s.constraints,assertion,s.function});
    };
    while(!pending.empty()){
        if(out.explored>=limits.states){out.complete=false;break;}++out.explored;
        auto s=std::move(pending.front());pending.pop_front();
        if(s.steps>=limits.steps){out.complete=false;continue;}
        if(!feasible(s.constraints))continue;
        auto active=function(s.function);if(!active){out.complete=false;continue;}
        const auto& block=active->block(s.block);
        auto finish=[&](ExecutionState next,std::optional<Value> returned){
            if(next.calls.empty()){next.returned=std::move(returned);out.completed.push_back(std::move(next));return;}
            auto frame=std::move(next.calls.back());next.calls.pop_back();
            if(frame.result&&!returned){out.complete=false;return;}
            next.function=std::move(frame.function);next.block=frame.block;next.predecessor=frame.predecessor;
            next.position=frame.position;next.values=std::move(frame.values);next.incoming=std::move(frame.incoming);
            if(frame.result)next.values[*frame.result]=std::move(*returned);
            ++next.steps;enqueue(std::move(next));
        };
        if(s.position>=block.instructions.size()){finish(std::move(s),{});continue;}
        const auto& i=block.instructions[s.position];using ir::Opcode;
        auto value=[&](std::size_t n){return read_value(s.values,i.arguments.at(n));};
        auto require_result=[&](){if(!i.result)throw std::invalid_argument("missing SSA result");return *i.result;};
        auto advance=[&](ExecutionState next){++next.position;++next.steps;enqueue(std::move(next));};
        auto successor=[&](ExecutionState next,ir::BlockId target){next.predecessor=next.block;next.block=target;next.position=0;next.incoming=next.values;++next.steps;enqueue(std::move(next));};
        try{
            switch(i.opcode){
            case Opcode::Alloc:{
                if(i.arguments.size()!=1)throw std::invalid_argument("bad allocation arity");
                auto size=integer(value(0));auto id=require_result();
                if(size.sort!=Sort::Integer)throw std::invalid_argument("noninteger allocation extent");
                auto invalid=s;invalid.constraints.push_back(Expr::binary(Kind::Le,size,Expr::integer(0)));
                failure(invalid,Fault::InvalidAllocation);
                s.constraints.push_back(Expr::binary(Kind::Gt,size,Expr::integer(0)));
                if(!feasible(s.constraints))break;
                auto limit=limits.allocation_cells;
                if(!evaluate(size)&&limits.symbolic_allocation_cells)
                    limit=limit?std::min(limit,limits.symbolic_allocation_cells):limits.symbolic_allocation_cells;
                if(limit){
                    auto max=index_literal(limit);auto outside=s.constraints;
                    outside.push_back(Expr::binary(Kind::Gt,size,max));
                    if(feasible(outside))out.complete=false;
                    s.constraints.push_back(Expr::binary(Kind::Le,size,max));
                    if(!feasible(s.constraints))break;
                }
                if(limits.allocation_may_fail){auto failed=s;failed.values[id]=Pointer{};advance(std::move(failed));}
                s.values[id]=s.memory.allocate_symbolic(size);advance(std::move(s));
                break;
            }
            case Opcode::Load: case Opcode::Store: case Opcode::Free:{
                auto p=pointer(value(0));std::size_t base=i.opcode==Opcode::Store?2:1;
                if(i.opcode!=Opcode::Free&&i.arguments.size()==base+1)p=shifted(p,integer(value(base)));
                else if(i.arguments.size()!=base)throw std::invalid_argument("bad heap operation arity");
                auto branches=i.opcode==Opcode::Free?releases(s.memory,p):access(s.memory,p);
                for(const auto& l:branches){
                    auto next=s;next.constraints.insert(next.constraints.end(),l.guard.begin(),l.guard.end());
                    if(!feasible(next.constraints))continue;
                    if(l.fault!=Fault::None){failure(next,l.fault);continue;}
                    if(i.opcode==Opcode::Free){if(p.object)next.memory.release(p.object);}
                    else if(i.opcode==Opcode::Store)next.memory.store(p.object,p.offset,value(1));
                    else {
                        for(const auto& r:read_cases(next.memory,p)){
                            auto loaded=next;loaded.constraints.insert(loaded.constraints.end(),r.guard.begin(),r.guard.end());
                            if(!feasible(loaded.constraints))continue;
                            if(!r.value){failure(loaded,Fault::Uninitialized);continue;}
                            loaded.values[require_result()]=*r.value;advance(std::move(loaded));
                        }
                        continue;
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
            case Opcode::Input:{auto id=require_result();s.values[id]=fresh("input"+std::to_string(id)+"_"+std::to_string(s.steps));advance(std::move(s));break;}
            case Opcode::Assert: case Opcode::Assume:{
                auto cond=as_boolean(integer(value(0)));
                if(i.opcode==Opcode::Assert){auto fail=s;fail.constraints.push_back(logical_not(cond));failure(fail,Fault::None,true);}
                s.constraints.push_back(std::move(cond));advance(std::move(s));break;
            }
            case Opcode::Call:{
                auto callee=i.symbol.empty()?nullptr:function(i.symbol);
                if(!callee||callee->parameters.size()!=i.arguments.size()||
                   (limits.call_depth&&s.calls.size()>=limits.call_depth)){out.complete=false;break;}
                std::map<ir::ValueId,Value> arguments;
                for(std::size_t n=0;n<i.arguments.size();++n)arguments.emplace(callee->parameters[n],value(n));
                s.calls.push_back({s.function,s.block,s.predecessor,s.position+1,i.result,
                    std::move(s.values),std::move(s.incoming)});
                s.function=callee->name;s.block=callee->entry;s.predecessor=ir::invalid_block;
                s.position=0;s.values=std::move(arguments);s.incoming=s.values;
                ++s.steps;enqueue(std::move(s));break;
            }
            case Opcode::Return:{
                if(i.arguments.size()>1)throw std::invalid_argument("unsupported return arity");
                std::optional<Value> returned;if(!i.arguments.empty())returned=value(0);
                finish(std::move(s),std::move(returned));break;
            }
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
inline Execution execute_program(const Functions& functions,const std::string& entry,
                                 ExecutionState initial={},Solver* solver=nullptr,Limits limits={}){
    const auto& f=functions.at(entry);
    return execute(f,std::move(initial),solver,limits,&functions);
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
