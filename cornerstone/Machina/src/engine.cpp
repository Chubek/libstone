#include "internal.hpp"
#include <algorithm>
#include <sstream>
namespace machina {
namespace {
Word binary(const std::string& op,Word a,Word b){
    if(op=="+")return a+b;
    if(op=="-")return a-b;
    if(op=="*")return a*b;
    if(op=="/")return div_word(a,b);
    if(op=="%")return rem_word(a,b);
    if(op=="<<")return a<<(b&63);
    if(op==">>")return ashr(a,b);
    if(op=="&")return a&b;
    if(op=="|")return a|b;
    if(op=="^")return a^b;
    if(op=="==")return a==b;
    if(op=="!=")return a!=b;
    if(op=="&&")return bool(a)&&bool(b);
    if(op=="||")return bool(a)||bool(b);
    if(op=="<")return signed_word(a)<signed_word(b);
    if(op==">")return signed_word(a)>signed_word(b);
    if(op=="<=")return signed_word(a)<=signed_word(b);
    if(op==">=")return signed_word(a)>=signed_word(b);
    throw Fault{Error::Internal};
}
struct Eval {
    State& s;std::vector<Word> vars;
    Word expr(const Expr& e){
        switch(e.kind){
        case Expr::Constant:return e.value;
        case Expr::Variable:return vars.at(e.id);
        case Expr::Unary:{auto a=expr(e.args[0]);
            if(e.text=="-")return Word{0}-a;
            if(e.text=="!")return !a;
            return ~a;}
        case Expr::Binary:{auto a=expr(e.args[0]);auto b=expr(e.args[1]);return binary(e.text,a,b);}
        case Expr::Call:
            if(e.text=="pop")return pop(s);
            if(e.text=="peek")return peek(s);
            if(e.text=="load")return get_slot(s,expr(e.args[0]));
            if(e.text=="read")return get_mem(s,expr(e.args[0]));
            if(e.text=="pc")return s.pc;
            if(e.text=="depth")return s.sp;
            if(e.text=="steps")return s.steps;
        }throw Fault{Error::Internal};
    }
    bool block(const std::vector<Statement>& b){
        for(auto& x:b){
            switch(x.kind){
            case Statement::Let:vars[x.id]=expr(x.args[0]);break;
            case Statement::Push:push(s,expr(x.args[0]));break;
            case Statement::Store:{auto a=expr(x.args[0]);auto v=expr(x.args[1]);set_slot(s,a,v);break;}
            case Statement::Write:{auto a=expr(x.args[0]);auto v=expr(x.args[1]);set_mem(s,a,v);break;}
            case Statement::Require:if(!expr(x.args[0]))throw Fault{Error::Requirement};break;
            case Statement::If:if(!block(expr(x.args[0])?x.yes:x.no))return false;break;
            case Statement::Next:++s.pc;return false;
            case Statement::Jump:s.pc=expr(x.args[0]);return false;
            case Statement::Halt:s.result=expr(x.args[0]);s.status=Status::Halted;return false;
            case Statement::Trap:throw Fault{Error::ExplicitTrap};
            }
        }return true;
    }
};

void run_reference(const Machine& m,const Program& p,State& s,Word budget,const Observer& observer){
    Eval eval{s,{}};
    while(begin_step(s,p.code.size(),budget)){
        const Op& op=p.code[s.pc];const auto& ins=m.instructions[op.code];
        if(observer)observer(s,op);
        try{
            auto before=s.sp;start_effect(s,ins.take,ins.give);
            eval.vars.resize(ins.locals);
            std::copy(op.args.begin(),op.args.end(),eval.vars.begin());
            if(eval.block(ins.body))throw Fault{Error::Internal};
            check_effect(s,before,ins.take,ins.give);
        }catch(const Fault& f){fail(s,f.code);}
    }
}
}
Runtime::Runtime(const Machine& m):stack_(m.stack_cap),slots_(m.slots_cap),memory_(m.memory_cap),machine_id_(m.fingerprint()){
    state_.stack=stack_.data();state_.slots=slots_.data();state_.memory=memory_.data();
    state_.stack_cap=stack_.size();state_.slot_cap=slots_.size();state_.memory_cap=memory_.size();
}
bool Runtime::equivalent(const Runtime& r)const{
    const auto& a=state_;const auto& b=r.state_;
    return a.sp==b.sp&&a.pc==b.pc&&a.steps==b.steps&&a.result==b.result&&a.status==b.status&&a.error==b.error
        &&a.sp<=stack_.size()&&b.sp<=r.stack_.size()&&std::equal(stack_.begin(),stack_.begin()+a.sp,r.stack_.begin())
        &&slots_==r.slots_&&memory_==r.memory_;
}
std::string status_name(Status s){switch(s){case Status::Running:return "running";case Status::Halted:return "halted";case Status::Trapped:return "trapped";case Status::Yielded:return "yielded";}return "unknown";}
std::string error_name(Error s){switch(s){case Error::None:return "none";case Error::StackUnderflow:return "stack-underflow";case Error::StackOverflow:return "stack-overflow";case Error::Bounds:return "bounds";case Error::DivideByZero:return "divide-by-zero";case Error::Requirement:return "requirement";case Error::ExplicitTrap:return "explicit-trap";case Error::BadPC:return "bad-pc";case Error::BadEffect:return "bad-effect";case Error::Internal:return "internal";}return "unknown";}
std::string Runtime::describe()const{
    std::ostringstream s;s<<"status="<<status_name(state_.status)<<" result="<<signed_word(state_.result)<<" pc="<<state_.pc<<" steps="<<state_.steps<<" stack="<<state_.sp<<" error="<<error_name(state_.error);return s.str();
}
void interpret(const Machine& m,const Program& p,Runtime& runtime,Word budget,Observer observer){
    verify(m,p);detail::ensure(runtime.machine_id()==m.fingerprint(),"runtime machine mismatch");
    runtime.resume();
    run_reference(m,p,runtime.state(),budget,observer);
}
ExecutionReport adaptive(const Machine& m,const Program& p,Runtime& r,Word budget,Policy policy){
    detail::ensure(policy.quantum&&policy.baseline_after<=policy.optimize_after,"invalid JIT policy");
    detail::ensure(r.machine_id()==m.fingerprint(),"runtime machine mismatch");
    verify(m,p);

    ExecutionReport report;
    std::unique_ptr<Jit> baseline,optimized;
    auto& s=r.state();
    while(budget&&(s.status==Status::Running||s.status==Status::Yielded)){
        const Word steps=s.steps;
        Word quantum=std::min(budget,policy.quantum);
        Word* tier_steps;
        if(steps>=policy.optimize_after){
            if(!optimized){
                auto options=policy.native;options.optimize=true;
                optimized=std::make_unique<Jit>(m,p,options);
            }
            optimized->run(r,quantum);
            tier_steps=&report.optimized_steps;
        }else if(steps>=policy.baseline_after){
            quantum=std::min(quantum,policy.optimize_after-steps);
            if(!baseline){
                auto options=policy.native;options.optimize=false;
                baseline=std::make_unique<Jit>(m,p,options);
            }
            baseline->run(r,quantum);
            tier_steps=&report.baseline_steps;
        }else{
            quantum=std::min(quantum,policy.baseline_after-steps);
            r.resume();
            run_reference(m,p,s,quantum,{});
            tier_steps=&report.interpreted_steps;
        }
        const Word used=s.steps-steps;
        *tier_steps+=used;
        budget-=used;
        if(!used)break;
    }
    if(!budget&&s.status==Status::Running)s.status=Status::Yielded;
    return report;
}
}
