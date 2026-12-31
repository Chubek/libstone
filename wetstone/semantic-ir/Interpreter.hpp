#pragma once
#include "IntegerSemantics.hpp"
#include <functional>
namespace wetstone::semantic {
enum class RunStatus { Returned, Trap, Undefined, AssertionFailed, Infeasible, Unrepresentable, Unsupported, Limit };
struct InputRequest {std::string function;Site site;Type type;std::size_t ordinal;};
using InputProvider=std::function<std::optional<BitValue>(const InputRequest&)>;
struct InterpreterOptions {std::size_t max_steps=100000,max_depth=64,max_trace=0;InputProvider input;};
struct TraceStep {std::string function;Site site;};
struct RunResult {
    RunStatus status=RunStatus::Unsupported;
    std::optional<BitValue> value;
    std::string message;
    std::size_t steps=0;
    std::vector<TraceStep> trace;
};
namespace detail {
struct FrameResult{RunStatus status;std::optional<BitValue> value;std::string message;};
inline RunStatus run_status(IntegerStatus status){
    switch(status){
    case IntegerStatus::Trap:return RunStatus::Trap;
    case IntegerStatus::Undefined:return RunStatus::Undefined;
    case IntegerStatus::Unrepresentable:return RunStatus::Unrepresentable;
    default:return RunStatus::Unsupported;
    }
}
class IntegerInterpreter {
    const Module& module;
    const InterpreterOptions& options;
    std::size_t steps=0,inputs=0;
    std::vector<TraceStep> trace;
    static FrameResult stop(RunStatus s,std::string msg){return {s,{},std::move(msg)};}
    bool tick(const std::string& name,Site site){
        if(steps>=options.max_steps)return false;
        ++steps;if(trace.size()<options.max_trace)trace.push_back({name,site});return true;
    }
    static bool concrete(const Type& t){return t.kind==Kind::Integer&&t.bits<=64&&t.bits;}
    FrameResult frame(const DefinitionFunction& def,const std::vector<BitValue>& args,std::size_t depth){
        using O=ir::Opcode;
        if(depth>=std::min(options.max_depth,std::size_t{256}))return stop(RunStatus::Limit,"call depth limit");
        const auto& f=def.function;const auto& body=f.body;const auto& sig=def.signature;
        if(args.size()!=sig.parameters.size())throw std::invalid_argument("runtime parameter count mismatch");
        if(sig.result.kind!=Kind::Void&&!concrete(sig.result))return stop(RunStatus::Unsupported,"non-concrete return type");
        std::map<ir::ValueId,BitValue> values;
        for(std::size_t i=0;i<args.size();++i){
            args[i].validate();if(args[i].type()!=sig.parameters[i])throw std::invalid_argument("runtime parameter type mismatch");
            values.emplace(body.parameters[i],args[i]);
        }
        auto get=[&](const ir::Operand& o,const Type& contextual)->BitValue{
            if(o.is_constant)return BitValue::immediate(o.literal,contextual);
            return values.at(o.value);
        };
        auto type_of=[&](const ir::Operand& o)->const Type&{return f.types.at(o.value);};
        auto cur=body.entry;std::optional<ir::BlockId> pred;
        for(;;){
            const auto& block=body.block(cur);std::size_t n=0;
            // Phi reads must all observe the previous predecessor state.
            std::vector<std::pair<ir::ValueId,BitValue>> phis;
            while(n<block.instructions.size()&&block.instructions[n].opcode==O::Phi){
                if(!tick(body.name,{cur,n}))return stop(RunStatus::Limit,"instruction budget");
                const auto& op=block.instructions[n];auto t=f.types.at(*op.result);
                if(!concrete(t))return stop(RunStatus::Unsupported,"non-concrete phi type");
                if(!pred)throw std::logic_error("verified phi has no predecessor");
                auto pos=std::find(op.phi_predecessors.begin(),op.phi_predecessors.end(),*pred);
                if(pos==op.phi_predecessors.end())throw std::logic_error("verified phi predecessor missing");
                phis.emplace_back(*op.result,get(op.arguments[std::size_t(pos-op.phi_predecessors.begin())],t));++n;
            }
            for(const auto& [r,v]:phis)values[r]=v;
            bool transferred=false;
            for(;n<block.instructions.size();++n){
                Site site{cur,n};
                if(!tick(body.name,site))return stop(RunStatus::Limit,"instruction budget");
                const auto& i=block.instructions[n];auto op=i.opcode;
                auto result_type=i.result?&f.types.at(*i.result):nullptr;
                if(result_type&&!concrete(*result_type))return stop(RunStatus::Unsupported,"non-concrete SSA result type");
                Metadata metadata;if(auto m=f.metadata.find(site);m!=f.metadata.end())metadata=m->second;
                if(metadata.atomic!=Ordering::None||(memory_operation(op)&&op!=O::Call)||op==O::AddressOf)
                    return stop(RunStatus::Unsupported,"memory/atomic semantics require a separate execution profile");
                auto put=[&](BitValue v){values[*i.result]=v;};
                auto test=[&](){return get(i.arguments.front(),boolean_type()).bits!=0;};
                switch(op){
                case O::Nop:break;
                case O::Constant:case O::Copy:put(get(i.arguments.front(),*result_type));break;
                case O::Input:{
                    if(!options.input)return stop(RunStatus::Unsupported,"input provider not supplied");
                    auto v=options.input({body.name,site,*result_type,inputs++});
                    if(!v)return stop(RunStatus::Unsupported,"missing dynamic input");
                    v->validate();if(v->type()!=*result_type)throw std::invalid_argument("dynamic input type mismatch");
                    put(*v);break;
                }
                case O::Assert:if(!test())return stop(RunStatus::AssertionFailed,"assertion is false");break;
                case O::Assume:if(!test())return stop(RunStatus::Infeasible,"assumption is false");break;
                case O::Return:
                    return {RunStatus::Returned,i.arguments.empty()?std::optional<BitValue>{}:std::optional<BitValue>{get(i.arguments.front(),sig.result)},{}};
                case O::Branch:case O::Jump:{
                    auto next=op==O::Jump?i.targets[0]:i.targets[test()?0:1];
                    pred=cur;cur=next;transferred=true;break;
                }
                case O::Call:{
                    auto callee=module.functions.find(i.symbol);
                    if(callee==module.functions.end())return stop(RunStatus::Unsupported,"external call has no executable body");
                    const auto& csig=callee->second.signature;
                    std::vector<BitValue> actual;
                    for(std::size_t k=0;k<i.arguments.size();++k){
                        if(!concrete(csig.parameters[k]))return stop(RunStatus::Unsupported,"non-concrete call argument");
                        actual.push_back(get(i.arguments[k],csig.parameters[k]));
                    }
                    auto call=frame(callee->second,actual,depth+1);
                    if(call.status==RunStatus::Trap&&metadata.exceptional_target){
                        cur=*metadata.exceptional_target;pred.reset();transferred=true;break;
                    }
                    if(call.status!=RunStatus::Returned)return call;
                    if(i.result)put(*call.value);
                    break;
                }
                case O::Sanitize:return stop(RunStatus::Unsupported,"sanitize marker requires a language-specific model");
                default:{
                    if(!arithmetic(op)&&!comparison(op)&&op!=O::Shr&&op!=O::BitAnd&&op!=O::BitOr&&op!=O::BitXor)
                        return stop(RunStatus::Unsupported,"unsupported concrete instruction");
                    const Type& t=comparison(op)?type_of(i.arguments[0].is_constant?i.arguments[1]:i.arguments[0]):*result_type;
                    if(!concrete(t))return stop(RunStatus::Unsupported,"non-concrete integer operation");
                    std::vector<BitValue> operands{get(i.arguments[0],t)};
                    if(i.arguments.size()==2){
                        // Shift counts have their own integer type; int64
                        // immediates retain their signed literal semantics.
                        auto rhs=(op==O::Shl||op==O::Shr)?
                            (i.arguments[1].is_constant?integer_type(64,true):type_of(i.arguments[1])):t;
                        if(!concrete(rhs))return stop(RunStatus::Unsupported,"non-concrete shift count");
                        operands.push_back(get(i.arguments[1],rhs));
                    }
                    auto eval=evaluate_integer(op,operands,metadata.overflow);
                    if(eval.status==IntegerStatus::Value){put(*eval.value);break;}
                    if(eval.status==IntegerStatus::Trap&&metadata.exceptional_target){
                        cur=*metadata.exceptional_target;pred.reset();transferred=true;break;
                    }
                    return stop(run_status(eval.status),eval.reason);
                }
                }
                if(transferred)break;
            }
            if(!transferred)throw std::logic_error("verified block failed to transfer control");
        }
    }
public:
    IntegerInterpreter(const Module& m,const InterpreterOptions& o):module(m),options(o){}
    RunResult run(const std::string& name,const std::vector<BitValue>& args){
        auto it=module.functions.find(name);
        if(it==module.functions.end())return {RunStatus::Unsupported,{},"entry function not defined",0,{}};
        auto r=frame(it->second,args,0);
        return {r.status,std::move(r.value),std::move(r.message),steps,std::move(trace)};
    }
};
}
inline RunResult execute_integer(const Module& m,const std::string& function,
                                 const std::vector<BitValue>& parameters={},const InterpreterOptions& options={}){
    verify_module(m);return detail::IntegerInterpreter(m,options).run(function,parameters);
}
}
