#pragma once
#include "Rewrite.hpp"

namespace Henpeck::proofgen {
struct VerifiedLimits {
    Limits ir{};
    std::size_t max_rewrites=4096, max_passes=64, max_rounds=4, max_unfold=32;
    std::size_t max_snapshot_bytes=16*1024*1024;
};
struct RewriteStep {
    std::size_t function{};
    std::vector<std::size_t> path{};
    RewriteRule rule{};
};
struct PassRecord {
    PassKind kind{};
    std::size_t parent{},begin{},end{}; // parent 0 is source; pass i is node i+1
};
struct PassPlan { PassKind kind{}; std::size_t parent{}; };
struct VerifiedArtifact {
    Program input,output;
    std::vector<RewriteStep> steps;
    std::vector<PassRecord> passes;
};
inline std::vector<PassKind> default_verified_pipeline(){
    return {PassKind::Scalars,PassKind::Products,PassKind::Control,PassKind::Substitution,
            PassKind::Datatypes,PassKind::Recursion};
}
namespace verified_detail {
inline const std::vector<RewriteRule>& rules(){
    static const std::vector<RewriteRule> rs={RewriteRule::Constant,RewriteRule::Projection,
        RewriteRule::Conditional,RewriteRule::EqualBranches,RewriteRule::Let,RewriteRule::Beta,
        RewriteRule::Identity,RewriteRule::Match,RewriteRule::Fold,RewriteRule::NatZero,
        RewriteRule::NatSuccessor,RewriteRule::Inline,RewriteRule::PairEta,
        RewriteRule::BooleanConditional};return rs;
}
inline bool valid_pass(PassKind p){return p>=PassKind::Scalars&&p<=PassKind::Inline;}
inline Expr& at(Program& p,const RewriteStep& step,const VerifiedLimits& limits){
    require(step.function<p.functions.size(),"certificate function out of range");
    bounded(step.path.size()<=limits.ir.depth,"certificate path depth exceeded");
    Expr* sub=&p.functions[step.function].body;
    for(auto i:step.path){require(i<sub->kids.size(),"certificate path out of range");sub=&sub->kids[i];}
    return *sub;
}
inline void checked_program(const Program& p,Budget& b){
    rewrite_detail::CopyBudget copies(b);
    copies.name(p.entry);
    for(auto& d:p.data){
        copies.name(d.name);
        for(auto& c:d.constructors){
            copies.name(c.name);
            for(auto& t:c.fields)copies.signature_type(t);
        }
    }
    for(auto& f:p.functions){
        copies.name(f.name);copies.signature_type(f.result);
        for(auto& a:f.params){copies.name(a.name);copies.signature_type(a.type);}
        copies.tree(f.body);
    }
    // Serializer also verifies the whole typed program, including call DAG,
    // type signatures, and canonical value/type encodings.
    (void)serialize(p,b.limits());
}
struct Chosen { RewriteStep step; Expr replacement; };
inline std::optional<Chosen> find(const Program& p,const Expr& e,std::size_t f,
        std::vector<std::size_t>& path,PassKind pass,Budget& b,const VerifiedLimits& limits){
    b.tick();b.depth(path.size());
    for(std::size_t i=0;i<e.kids.size();++i){
        path.push_back(i);auto r=find(p,e.kids[i],f,path,pass,b,limits);path.pop_back();if(r)return r;
    }
    for(auto rule:rules())if(permits(pass,rule)){
        auto replacement=rewrite_detail::derive(p,e,rule,b,limits.max_unfold);
        if(replacement&&*replacement!=e)return Chosen{{f,path,rule},std::move(*replacement)};
    }
    return {};
}
inline void limits_for(const VerifiedArtifact& a,const VerifiedLimits& l){
    bounded(a.steps.size()<=l.max_rewrites&&a.passes.size()<=l.max_passes,"certificate length limit");
}
inline void certificate_shape(const VerifiedArtifact& a,const VerifiedLimits& l){
    limits_for(a,l);
    std::size_t consumed=0;
    for(std::size_t i=0;i<a.passes.size();++i){
        const auto& pass=a.passes[i];
        require(valid_pass(pass.kind)&&pass.parent<=i&&pass.begin==consumed&&
                pass.end>=pass.begin&&pass.end<=a.steps.size(),"malformed pass DAG");
        for(;consumed<pass.end;++consumed){
            const auto& step=a.steps[consumed];
            require(permits(pass.kind,step.rule),"rewrite not admitted in claimed pass");
            require(step.function<a.input.functions.size(),"certificate function out of range");
            bounded(step.path.size()<=l.ir.depth&&step.path.size()<=512,"certificate path depth exceeded");
        }
    }
    require(consumed==a.steps.size(),"unclaimed rewrite steps");
}
inline bool branching(const std::vector<PassPlan>& plans){
    for(std::size_t i=0;i<plans.size();++i)if(plans[i].parent!=i)return true;
    return false;
}
// An explicit branching DAG may retain earlier states. Retain only nodes
// that still have consumers, and charge their canonical serialized size.
// A stage has one semantic parent; different branches never silently merge.
class States {
    std::vector<std::size_t> uses_,sizes_;
    std::vector<std::optional<Program>> states_;
    std::size_t bytes_{};
    Budget& budget_;
    const VerifiedLimits& limits_;
public:
    States(const std::vector<PassPlan>& plans,Budget& b,const VerifiedLimits& l):
        uses_(plans.size()+1),sizes_(plans.size()+1),states_(plans.size()+1),budget_(b),limits_(l){
        for(std::size_t i=0;i<plans.size();++i){
            require(valid_pass(plans[i].kind)&&plans[i].parent<=i,"non-topological pass DAG");
            ++uses_[plans[i].parent];
        }
    }
    void save(std::size_t node,Program p){
        if(!uses_[node])return;
        auto size=serialize(p,budget_.limits()).size();
        bounded(size<=limits_.max_snapshot_bytes-bytes_,"pass snapshot byte limit");
        sizes_[node]=size;bytes_+=size;states_[node]=std::move(p);
    }
    Program get(std::size_t node){
        require(uses_[node]&&states_[node].has_value(),"missing pass parent");
        if(--uses_[node]){checked_program(*states_[node],budget_);return *states_[node];}
        Program p=std::move(*states_[node]);states_[node].reset();bytes_-=sizes_[node];return p;
    }
};
inline void run_pass(VerifiedArtifact& a,PassKind pass,std::size_t parent,Budget& b,const VerifiedLimits& l){
    bounded(a.passes.size()<l.max_passes,"verified pass budget exhausted");
    PassRecord r{pass,parent,a.steps.size(),a.steps.size()};
    for(;;){
        std::optional<Chosen> chosen;
        for(std::size_t i=0;i<a.output.functions.size()&&!chosen;++i){
            std::vector<std::size_t> path;
            chosen=find(a.output,a.output.functions[i].body,i,path,pass,b,l);
        }
        if(!chosen)break;
        bounded(a.steps.size()<l.max_rewrites,"verified rewrite budget exhausted");
        at(a.output,chosen->step,l)=std::move(chosen->replacement);
        checked_program(a.output,b);
        a.steps.push_back(std::move(chosen->step));
    }
    r.end=a.steps.size();a.passes.push_back(r);
}
}
// Composer/scheduler is untrusted: the independently replayable artifact
// records each local path and rule, then the exact resulting checked program.
inline VerifiedArtifact compile_verified(const Program& input,const VerifiedLimits& l={},
        const std::vector<PassKind>& pipeline=default_verified_pipeline()){
    Budget b(l.ir);verified_detail::checked_program(input,b);
    bounded(pipeline.size()<=l.max_passes,"verified pipeline too long");
    for(auto p:pipeline)require(verified_detail::valid_pass(p),"invalid pipeline pass");
    VerifiedArtifact a;a.input=input;a.output=input;
    for(std::size_t round=0;round<l.max_rounds;++round){
        const auto previous=a.steps.size();
        for(auto pass:pipeline)
            verified_detail::run_pass(a,pass,a.passes.size(),b,l);
        if(a.steps.size()==previous||pipeline.empty())break;
    }
    return a;
}
// Explicitly branched schedules allow experimentation with several verified
// optimization alternatives. The last stage is the selected output node.
inline VerifiedArtifact compile_verified_dag(const Program& input,const std::vector<PassPlan>& plans,
                                              const VerifiedLimits& l={}){
    bounded(plans.size()<=l.max_passes,"verified pass DAG limit");
    Budget b(l.ir);verified_detail::checked_program(input,b);
    VerifiedArtifact a;a.input=input;a.output=input;
    std::optional<verified_detail::States> states;
    if(verified_detail::branching(plans)){states.emplace(plans,b,l);states->save(0,input);}
    for(std::size_t i=0;i<plans.size();++i){
        require(verified_detail::valid_pass(plans[i].kind),"invalid pipeline pass");
        if(states)a.output=states->get(plans[i].parent);
        verified_detail::run_pass(a,plans[i].kind,plans[i].parent,b,l);
        if(states&&i+1<plans.size())states->save(i+1,std::move(a.output));
    }
    return a;
}
// A proof's identity is pinned by the caller's expected input, not by the
// untrusted embedded source. The checker knows no optimizer strategy.
inline bool replay_verified(const Program& expected,const VerifiedArtifact& a,const VerifiedLimits& l={}){
    try{
        Budget b(l.ir);verified_detail::certificate_shape(a,l);
        verified_detail::checked_program(expected,b);
        verified_detail::checked_program(a.input,b);
        verified_detail::checked_program(a.output,b);
        require(expected==a.input,"certificate source mismatch");
        auto p=expected;std::size_t consumed=0;
        std::vector<PassPlan> plans;
        for(auto& pass:a.passes)plans.push_back({pass.kind,pass.parent});
        std::optional<verified_detail::States> states;
        if(verified_detail::branching(plans)){states.emplace(plans,b,l);states->save(0,expected);}
        for(std::size_t i=0;i<a.passes.size();++i){
            if(states)p=states->get(a.passes[i].parent);
            b.tick();const auto& pass=a.passes[i];
            for(;consumed<pass.end;++consumed){
                auto& s=a.steps[consumed];
                auto& old=verified_detail::at(p,s,l);
                auto replacement=rewrite_detail::derive(p,old,s.rule,b,l.max_unfold);
                require(replacement.has_value()&&*replacement!=old,"local rewrite proof rejected");
                old=std::move(*replacement);
                verified_detail::checked_program(p,b);
            }
            if(states&&i+1<a.passes.size())states->save(i+1,std::move(p));
        }
        return p==a.output;
    }catch(const std::exception&){return false;}
}
// Graft the second proof's source onto the selected node of the first DAG.
// Check the completely composed proof under the supplied limits as well.
inline VerifiedArtifact compose_verified(const Program& expected,const VerifiedArtifact& first,
        const VerifiedArtifact& second,const VerifiedLimits& l={}){
    verified_detail::limits_for(first,l);
    verified_detail::limits_for(second,l);
    bounded(second.passes.size()<=l.max_passes-first.passes.size()&&
            second.steps.size()<=l.max_rewrites-first.steps.size(),"composed proof length limit");
    require(replay_verified(expected,first,l)&&replay_verified(first.output,second,l),
            "proof composition premise rejected");
    auto passes=first.passes;
    auto steps=first.steps;
    for(auto p:second.passes){
        p.parent+=first.passes.size();p.begin+=first.steps.size();p.end+=first.steps.size();
        passes.push_back(p);
    }
    steps.insert(steps.end(),second.steps.begin(),second.steps.end());
    VerifiedArtifact composed{expected,second.output,std::move(steps),std::move(passes)};
    require(replay_verified(expected,composed,l),"composed proof rejected");
    return composed;
}

// A portable SSA profile for the scalar, pure entry function. Block 0 takes
// the entry arguments; a Jump passes one value to a join's block parameter.
// Register IDs are global; a Branch passes no block arguments.
struct SSAParameter {
    std::size_t id{};
    Ty type{};
};
struct SSAInstruction {
    std::size_t result{};
    Ty type{};
    Op op{};
    std::string text;
    std::vector<std::size_t> operands;
};
enum class SSAExitKind { Return, Jump, Branch };
struct SSAExit {
    SSAExitKind kind{};
    std::size_t value{};
    std::vector<std::size_t> targets;
};
struct SSABlock {
    std::vector<SSAParameter> params;
    std::vector<SSAInstruction> instructions;
    SSAExit exit;
};
struct SSAGraph {
    std::vector<SSABlock> blocks;
};

namespace ssa_detail {
using Env=std::map<std::string,std::size_t,std::less<>>;
inline bool scalar(const Type& t){return ir_detail::equality_type(t);}
inline bool instruction(Op op){return op==Op::Unit||op==Op::Bool||op==Op::Number||op==Op::Prim;}
inline void depth(Budget& budget,std::size_t d){
    budget.tick();budget.depth(d);bounded(d<=512,"SSA expansion depth limit");
}
class Lower {
    const Program& p_;
    Budget budget_;
    SSAGraph g_;
    std::size_t next_{},text_bytes_{};
    std::size_t fresh(){
        bounded(next_<budget_.limits().nodes,"SSA value limit");
        return next_++;
    }
    std::size_t block(){
        bounded(g_.blocks.size()<budget_.limits().nodes,"SSA block limit");
        g_.blocks.emplace_back();
        return g_.blocks.size()-1;
    }
    std::size_t lower(const Expr& e,const Env& env,std::size_t& current,std::size_t d){
        depth(budget_,d);require(scalar(e.type),"SSA requires scalar expressions");
        switch(e.op){
        case Op::Var:return env.at(e.text);
        case Op::Let:{
            auto value=lower(e.kids[0],env,current,d+1);
            auto nested=env;nested[e.text]=value;
            return lower(e.kids[1],nested,current,d+1);
        }
        case Op::Call:{
            const auto& f=function(p_,e.text);
            Env nested;
            for(std::size_t i=0;i<e.kids.size();++i)
                nested.emplace(f.params[i].name,lower(e.kids[i],env,current,d+1));
            return lower(f.body,nested,current,d+1);
        }
        case Op::If:{
            auto condition=lower(e.kids[0],env,current,d+1);
            auto yes=block(),no=block();
            g_.blocks[current].exit={SSAExitKind::Branch,condition,{yes,no}};
            auto positive=lower(e.kids[1],env,yes,d+1);
            auto negative=lower(e.kids[2],env,no,d+1);
            current=block();
            g_.blocks[yes].exit={SSAExitKind::Jump,positive,{current}};
            g_.blocks[no].exit={SSAExitKind::Jump,negative,{current}};
            auto result=fresh();
            g_.blocks[current].params.push_back({result,e.type.kind});
            return result;
        }
        default:{
            require(instruction(e.op),"expression is outside the scalar SSA profile");
            std::vector<std::size_t> operands;
            for(auto& child:e.kids)operands.push_back(lower(child,env,current,d+1));
            auto result=fresh();
            bounded(e.text.size()<=budget_.limits().bytes-text_bytes_,"SSA text byte limit");
            text_bytes_+=e.text.size();
            g_.blocks[current].instructions.push_back({result,e.type.kind,e.op,e.text,std::move(operands)});
            return result;
        }
        }
    }
public:
    Lower(const Program& p,Limits l):p_(p),budget_(l){}
    SSAGraph run(){
        verified_detail::checked_program(p_,budget_);
        auto current=block();
        Env env;
        const auto& f=entry(p_);
        for(auto& p:f.params){
            require(scalar(p.type),"SSA requires scalar parameters");
            auto id=fresh();env.emplace(p.name,id);
            g_.blocks[0].params.push_back({id,p.type.kind});
        }
        auto value=lower(f.body,env,current,0);
        g_.blocks[current].exit={SSAExitKind::Return,value,{}};
        return std::move(g_);
    }
};

// Consume a proposed graph against the source syntax without running Lower.
// The environment relates lexical names to available dominating SSA definitions.
class Check {
    const Program& p_;
    const SSAGraph& g_;
    Budget budget_;
    std::set<std::size_t> blocks_,defs_;
    struct Cursor { std::size_t block{},next{}; };
    void define(std::size_t id){
        budget_.tick();
        bounded(id<budget_.limits().nodes,"SSA value ID limit");
        require(defs_.insert(id).second,"SSA value already defined");
    }
    Cursor enter(std::size_t id,std::size_t arity){
        budget_.tick();
        require(id<g_.blocks.size()&&blocks_.insert(id).second,"invalid or reused SSA block");
        require(g_.blocks[id].params.size()==arity,"SSA block parameter count mismatch");
        return {id,0};
    }
    std::size_t param(Cursor in,std::size_t index,const Type& type){
        auto p=g_.blocks[in.block].params[index];
        require(scalar(type)&&type.kind==p.type,"SSA parameter type mismatch");
        define(p.id);return p.id;
    }
    const SSAExit& exit(Cursor in,SSAExitKind kind,std::size_t value,std::size_t edges){
        budget_.tick();
        const auto& b=g_.blocks[in.block];
        require(in.next==b.instructions.size()&&b.exit.kind==kind&&b.exit.value==value&&
                b.exit.targets.size()==edges,"SSA terminator does not implement source control flow");
        return b.exit;
    }
    std::size_t match(const Expr& e,const Env& env,Cursor& in,std::size_t d){
        depth(budget_,d);require(scalar(e.type),"SSA requires scalar expressions");
        switch(e.op){
        case Op::Var:return env.at(e.text);
        case Op::Let:{
            auto value=match(e.kids[0],env,in,d+1);
            auto nested=env;nested[e.text]=value;
            return match(e.kids[1],nested,in,d+1);
        }
        case Op::Call:{
            const auto& f=function(p_,e.text);
            Env nested;
            for(std::size_t i=0;i<e.kids.size();++i)
                nested.emplace(f.params[i].name,match(e.kids[i],env,in,d+1));
            return match(f.body,nested,in,d+1);
        }
        case Op::If:{
            auto condition=match(e.kids[0],env,in,d+1);
            const auto& branch=exit(in,SSAExitKind::Branch,condition,2);
            auto yes=enter(branch.targets[0],0);
            auto positive=match(e.kids[1],env,yes,d+1);
            auto join=exit(yes,SSAExitKind::Jump,positive,1).targets[0];
            auto no=enter(branch.targets[1],0);
            auto negative=match(e.kids[2],env,no,d+1);
            require(exit(no,SSAExitKind::Jump,negative,1).targets[0]==join,"SSA join disagreement");
            in=enter(join,1);
            return param(in,0,e.type);
        }
        default:{
            require(instruction(e.op),"expression is outside the scalar SSA profile");
            std::vector<std::size_t> operands;
            for(auto& child:e.kids)operands.push_back(match(child,env,in,d+1));
            const auto& instructions=g_.blocks[in.block].instructions;
            require(in.next<instructions.size(),"missing SSA instruction");
            const auto& actual=instructions[in.next++];
            require(actual.op==e.op&&actual.type==e.type.kind&&actual.text==e.text&&
                    actual.operands==operands,"SSA instruction does not implement source expression");
            define(actual.result);
            return actual.result;
        }
        }
    }
public:
    Check(const Program& p,const SSAGraph& g,Limits l):p_(p),g_(g),budget_(l){}
    void run(){
        bounded(g_.blocks.size()<=budget_.limits().nodes,"SSA block limit");
        verified_detail::checked_program(p_,budget_);
        const auto& f=entry(p_);
        auto in=enter(0,f.params.size());
        Env env;
        for(std::size_t i=0;i<f.params.size();++i)env.emplace(f.params[i].name,param(in,i,f.params[i].type));
        auto value=match(f.body,env,in,0);
        exit(in,SSAExitKind::Return,value,0);
        require(blocks_.size()==g_.blocks.size(),"unclaimed SSA blocks");
    }
};
}

inline std::string serialize_ssa(const SSAGraph& graph,Limits l={});
inline bool replay_ssa(const Program& expected,const SSAGraph& graph,Limits l={}){
    try{
        ssa_detail::Check(expected,graph,l).run();
        (void)serialize_ssa(graph,l);
        return true;
    }catch(const std::exception&){return false;}
}
inline SSAGraph lower_verified_ssa(const Program& input,Limits l={}){
    auto graph=ssa_detail::Lower(input,l).run();
    require(replay_ssa(input,graph,l),"SSA lowering proof rejected");
    return graph;
}
inline bool replay_verified_ssa(const Program& expected,const VerifiedArtifact& rewrites,
        const SSAGraph& graph,const VerifiedLimits& l={}){
    return replay_verified(expected,rewrites,l)&&replay_ssa(rewrites.output,graph,l.ir);
}
inline Value evaluate_ssa(const Program& expected,const SSAGraph& graph,
        const std::vector<Value>& args={},Limits l={}){
    require(replay_ssa(expected,graph,l),"SSA evaluation requires replay");
    const auto& params=graph.blocks[0].params;
    require(args.size()==params.size(),"SSA argument arity mismatch");
    std::map<std::size_t,Value> values;
    Budget budget(l);
    for(std::size_t i=0;i<args.size();++i){
        const auto& v=args[i];
        require(v.type==Type{params[i].type}&&v.fields.empty()&&!v.closure&&v.constructor.empty(),
                "SSA argument type mismatch");
        if(numeric(v.type)){
            require(v.type.kind==Ty::Int||v.number.sign()>=0,"negative SSA unsigned argument");
            bounded(v.number.bit_length()<=l.bits,"SSA argument bit limit");
            require(v.type.kind!=Ty::BV64||v.number.bit_length()<=64,"SSA word argument overflow");
        }
        values.emplace(params[i].id,v);
    }
    std::size_t id=0;
    for(;;){
        budget.tick();
        const auto& b=graph.blocks[id];
        for(auto& ins:b.instructions){
            budget.tick();
            Type t{ins.type};
            Value value;
            switch(ins.op){
            case Op::Unit:value=unit_value();break;
            case Op::Bool:value=boolean_value(ins.text=="true");break;
            case Op::Number:value=numeric_value(literal(ins.text,t,l),t);break;
            case Op::Prim:{
                std::vector<Value> operands;
                for(auto operand:ins.operands)operands.push_back(values.at(operand));
                value=eval_primitive(ins.text,t,operands,budget);break;
            }
            default:throw Error("nonexecutable SSA instruction");
            }
            values.emplace(ins.result,std::move(value));
        }
        const auto& value=values.at(b.exit.value);
        if(b.exit.kind==SSAExitKind::Return)return value;
        if(b.exit.kind==SSAExitKind::Branch)id=b.exit.targets[value.boolean?0:1];
        else{
            id=b.exit.targets[0];
            values.emplace(graph.blocks[id].params[0].id,value);
        }
    }
}
}

#include "VerifiedWire.hpp"
