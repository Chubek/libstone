#pragma once
#include "../../Logics/Hoare.hpp"

namespace henpeck::algorithms::symbolic_execution {
namespace fp=Firestone::proof;
using logics::Command;

// Deterministic imperative scalar language from Henpeck Hoare. Variables are
// explicit and typed; all expressions are total mathematical operations.
struct Program {
    std::set<fp::Term> variables;
    fp::Term precondition;
    Command code;
    fp::Term postcondition;
};
using Location=std::vector<std::size_t>;
using Rankings=std::map<Location,std::vector<fp::Term>>;
enum class Event {Assign,Assert,BranchTrue,BranchFalse,LoopHavoc,LoopEnter,LoopExit};
struct Step {
    Location location;
    Event event;
    friend bool operator==(const Step& a,const Step& b){return a.location==b.location&&a.event==b.event;}
};
struct Path {
    fp::Substitution store;
    fp::Context condition;
    std::vector<Step> trace;
    bool summarized=false; // havoc overapproximates loop iteration counts
    friend bool operator==(const Path& a,const Path& b){
        return a.store==b.store&&a.condition==b.condition&&a.trace==b.trace&&a.summarized==b.summarized;
    }
};
enum class Origin {Assertion,Postcondition,InvariantEntry,InvariantPreservation,WeakestPrecondition,LoopBound,RankNonnegative,RankDecrease};
struct Obligation {
    Origin origin;
    Location location;
    std::string role;
    std::vector<Step> trace;
    bool summarized;
    fp::Judgment judgment;
    friend bool operator==(const Obligation& a,const Obligation& b){
        return a.origin==b.origin&&a.location==b.location&&a.role==b.role&&a.trace==b.trace&&
            a.summarized==b.summarized&&a.judgment==b.judgment;
    }
};
enum class Mode {Paths,WeakestPrecondition,Both,BoundedPaths};
struct Plan {std::vector<Path> exits;std::vector<Obligation> obligations;};

namespace detail {
inline void validate_mode(Mode mode,std::size_t unroll,const fp::Limits& limits){
    fp::require(mode==Mode::Paths||mode==Mode::WeakestPrecondition||mode==Mode::Both||
        mode==Mode::BoundedPaths,"invalid verification mode");
    fp::require(mode==Mode::BoundedPaths||unroll==0,"iteration bound requires bounded paths");
    fp::bounded(unroll<=limits.nodes,"loop iteration bound exceeds node limit");
}
inline bool scalar(const fp::Type& t){return t.kind()==fp::Sort::Bool||fp::numeric(t.kind());}
inline void scalar_expression(const fp::Term& t,const Program& p,fp::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);fp::require(scalar(t.type()),"non-scalar program expression");
    if(t.op()==fp::Op::Free)fp::require(p.variables.count(t)!=0,"undeclared program variable");
    fp::require(t.op()!=fp::Op::Bound&&t.op()!=fp::Op::Constant&&t.op()!=fp::Op::Apply&&
        !fp::is_binder(t.op()),"program expressions must be ground-in-variables and quantifier-free");
    for(const auto& a:t.args())scalar_expression(a,p,b,depth+1);
}
inline void validate_command(const fp::Theory& t,const Program& p,const Command& c,fp::Budget& b,std::size_t d){
    b.tick();b.depth(d);
    using K=Command::Kind;
    const auto& terms=c.terms();
    const auto& children=c.children();
    // Command factories create valid shapes, but a moved-from command can
    // still reach these public entry points.
    switch(c.kind()){
    case K::Skip:fp::require(terms.empty()&&children.empty(),"malformed skip");break;
    case K::Assign:fp::require(terms.size()==2&&children.empty(),"malformed assignment");break;
    case K::Assert:fp::require(terms.size()==1&&children.empty(),"malformed assertion");break;
    case K::Sequence:fp::require(terms.empty(),"malformed sequence");break;
    case K::If:fp::require(terms.size()==1&&children.size()==2,"malformed branch");break;
    case K::While:fp::require(terms.size()==2&&children.size()==1,"malformed loop");break;
    default:throw fp::Error("unknown command");
    }
    if(c.kind()==K::Assign){
        fp::require(p.variables.count(terms[0])!=0,"assignment to undeclared variable");
        fp::require(terms[0].type()==terms[1].type(),"assignment type mismatch");
    }
    for(const auto& term:terms){
        if(c.kind()==K::Assign)t.validate(term,b);
        else t.proposition(term,b);
        scalar_expression(term,p,b);
    }
    for(const auto& child:children)validate_command(t,p,child,b,d+1);
}
inline void validate(const fp::Theory& t,const Program& p,fp::Budget& b){
    fp::require(t.logic()==fp::Logic::ClassicalHOL&&t.axioms().empty(),"program semantics require axiom-free classical theory");
    fp::bounded(p.variables.size()<=b.limits().nodes,"variable limit");
    std::set<std::string> names;
    for(const auto& v:p.variables){
        b.tick();t.validate(v,b);
        fp::require(v.op()==fp::Op::Free&&!v.contains_local()&&scalar(v.type()),"invalid variable");
        fp::require(v.symbol().compare(0,4,"$se.")!=0,"reserved symbolic namespace");
        fp::require(names.insert(v.symbol()).second,"duplicate variable name");
    }
    t.proposition(p.precondition,b);scalar_expression(p.precondition,p,b);
    t.proposition(p.postcondition,b);scalar_expression(p.postcondition,p,b);
    validate_command(t,p,p.code,b,1);
}
inline Location child(Location loc,std::size_t i){loc.push_back(i);return loc;}
inline std::size_t location_bytes(const Location& loc,std::size_t limit){
    fp::bounded(loc.size()<=limit/sizeof(std::size_t),"program location byte limit");
    return loc.size()*sizeof(std::size_t);
}
inline std::set<fp::Term> modifies(const Command& c,fp::Budget& b,std::size_t d=1){
    b.tick();b.depth(d);std::set<fp::Term> out;
    if(c.kind()==Command::Kind::Assign)out.insert(c.terms()[0]);
    for(const auto& ch:c.children()){
        auto inner=modifies(ch,b,d+1);for(const auto& v:inner){b.tick();out.insert(v);}
    }
    return out;
}
class Executor {
    const fp::Theory& theory_;
    const Program& p_;
    fp::Budget b_;
    const std::optional<std::size_t> unroll_;
    const Rankings* rankings_;
    std::set<Location> seen_ranks_;
    Plan plan_;
    std::size_t objects_=0,bytes_=0,fresh_=0;
    void byte_count(std::size_t n){
        fp::bounded(n<=b_.limits().bytes-bytes_,"symbolic evidence byte limit");bytes_+=n;
    }
    void object_count(){
        fp::bounded(objects_<b_.limits().nodes,"symbolic evidence object limit");++objects_;
    }
    void term_count(const fp::Term& t){
        b_.tick();b_.depth(t.depth());byte_count(t.key().size());
    }
    void count_trace(const std::vector<Step>& steps){
        for(const auto& s:steps){
            b_.tick();byte_count(sizeof(Event));
            byte_count(location_bytes(s.location,b_.limits().bytes));
        }
    }
    void count_judgment(const fp::Judgment& j){
        for(const auto& a:j.assumptions)term_count(a);
        term_count(j.conclusion);object_count();
    }
    void append(std::vector<Path>& paths,Path v){
        object_count();count_trace(v.trace);
        for(const auto& term:v.condition)term_count(term);
        for(const auto& item:v.store){term_count(item.first);term_count(item.second);}
        paths.push_back(std::move(v));
    }
    void event(Path& path,const Location& location,Event e){
        fp::bounded(path.trace.size()<b_.limits().nodes,"symbolic trace limit");b_.tick();
        path.trace.push_back({location,e});
    }
    fp::Term value(const fp::Term& t,const Path& path){return fp::substitute(t,path.store,b_);}
    void add(Origin o,Location loc,std::string role,const Path& path,fp::Term goal){
        fp::Judgment j{path.condition,std::move(goal)};theory_.validate(j,b_);
        count_judgment(j);count_trace(path.trace);byte_count(role.size());
        byte_count(location_bytes(loc,b_.limits().bytes));
        plan_.obligations.push_back({o,std::move(loc),std::move(role),path.trace,path.summarized,std::move(j)});
    }
    std::vector<Path> unroll_loop(const Command& c,Path path,const Location& loc,std::size_t depth){
        std::vector<Path> exits,frontier;
        const auto body_location=child(loc,0);
        append(frontier,std::move(path));
        for(std::size_t iteration=0;!frontier.empty();++iteration){
            const bool at_bound=iteration==*unroll_;
            std::vector<Path> next;
            for(auto& head:frontier){
                auto guard=value(c.terms()[0],head);
                auto stop=fp::negate(guard);
                if(at_bound)
                    add(Origin::LoopBound,loc,"loop guard false at iteration bound",head,stop);
                auto exit=at_bound?std::move(head):head;
                exit.condition.insert(std::move(stop));
                event(exit,loc,Event::LoopExit);
                append(exits,std::move(exit));
                if(at_bound)continue;
                head.condition.insert(std::move(guard));
                event(head,loc,Event::LoopEnter);
                for(auto& tail:execute(c.children()[0],std::move(head),body_location,depth+1))
                    append(next,std::move(tail));
            }
            frontier=std::move(next);
        }
        return exits;
    }
    std::vector<Path> execute(const Command& c,Path path,const Location& loc,std::size_t depth){
        b_.tick();b_.depth(depth);using K=Command::Kind;
        const auto& t=c.terms();
        std::vector<Path> out;
        switch(c.kind()){
        case K::Skip:append(out,std::move(path));return out;
        case K::Assign:{
            auto rhs=value(t[1],path);path.store.insert_or_assign(t[0],std::move(rhs));
            event(path,loc,Event::Assign);append(out,std::move(path));return out;
        }
        case K::Assert:{
            auto goal=value(t[0],path);
            event(path,loc,Event::Assert);add(Origin::Assertion,loc,"assertion safety",path,goal);
            // Assertion failure stops concrete execution. The continuing
            // path may assume the assertion; its safety is a separate VC.
            path.condition.insert(goal);append(out,std::move(path));return out;
        }
        case K::Sequence:{
            append(out,std::move(path));
            for(std::size_t i=0;i<c.children().size();++i){
                std::vector<Path> next;
                for(auto& prev:out)for(auto& successor:execute(c.children()[i],std::move(prev),child(loc,i),depth+1))
                    append(next,std::move(successor));
                out=std::move(next);
            }
            return out;
        }
        case K::If:{
            auto guard=value(t[0],path);auto yes=path,no=std::move(path);
            yes.condition.insert(guard);no.condition.insert(fp::negate(guard));
            event(yes,loc,Event::BranchTrue);event(no,loc,Event::BranchFalse);
            // Both branches, including infeasible branches, are retained;
            // dropping one requires a checked infeasibility certificate.
            for(auto& branch:execute(c.children()[0],std::move(yes),child(loc,0),depth+1))append(out,std::move(branch));
            for(auto& branch:execute(c.children()[1],std::move(no),child(loc,1),depth+1))append(out,std::move(branch));
            return out;
        }
        case K::While:{
            if(unroll_)return unroll_loop(c,std::move(path),loc,depth);
            add(Origin::InvariantEntry,loc,"loop invariant entry",path,value(t[1],path));
            // Havoc all and only transitively assigned variables. Nonmodified
            // variables and the initial-path constraints are preserved.
            auto assigned=modifies(c.children()[0],b_);
            for(const auto& v:assigned){
                b_.tick();fp::bounded(fresh_<b_.limits().nodes,"fresh symbolic atom limit");
                path.store.insert_or_assign(v,fp::Term::free("$se.havoc."+std::to_string(fresh_++),v.type()));
            }
            path.summarized=true;event(path,loc,Event::LoopHavoc);
            path.condition.insert(value(t[1],path));
            auto guard=value(t[0],path);auto body=path;
            body.condition.insert(guard);event(body,loc,Event::LoopEnter);
            std::vector<fp::Term> ranks,before;
            if(rankings_){
                auto it=rankings_->find(loc);
                fp::require(it!=rankings_->end(),"loop lacks ranking tuple");
                fp::require(!it->second.empty(),"empty loop ranking tuple");
                fp::bounded(it->second.size()<=16,"ranking arity limit");
                seen_ranks_.insert(loc);ranks=it->second;
                for(const auto& r:ranks){
                    theory_.validate(r,b_);scalar_expression(r,p_,b_);
                    fp::require(r.type()==fp::Type::integer(),"ranking coordinates must be mathematical Int");
                    before.push_back(value(r,body));
                    add(Origin::RankNonnegative,loc,"loop rank nonnegative at entry",body,
                        fp::binary(fp::Op::Le,fp::integer(0),before.back()));
                }
            }
            for(const auto& tail:execute(c.children()[0],std::move(body),child(loc,0),depth+1)){
                add(Origin::InvariantPreservation,loc,"loop invariant preservation",tail,value(t[1],tail));
                if(rankings_){
                    auto lex=fp::Term::truth(false);
                    for(std::size_t i=ranks.size();i>0;--i){
                        auto after=value(ranks[i-1],tail);
                        auto less=fp::binary(fp::Op::Lt,after,before[i-1]);
                        if(i==ranks.size())lex=less;
                        else lex=fp::disjunction(less,fp::conjunction(fp::equal(after,before[i-1]),lex));
                    }
                    add(Origin::RankDecrease,loc,"loop rank strictly decreases",tail,lex);
                }
            }
            path.condition.insert(fp::negate(guard));event(path,loc,Event::LoopExit);
            append(out,std::move(path));return out;
        }
        }
        throw fp::Error("unknown symbolic command");
    }
public:
    Executor(const fp::Theory& t,const Program& p,fp::Limits limits,std::optional<std::size_t> unroll,const Rankings* rankings=nullptr)
        :theory_(t),p_(p),b_(limits),unroll_(unroll),rankings_(rankings){}
    std::size_t steps_used()const noexcept{return b_.used();}
    Plan run(Mode mode){
        validate(theory_,p_,b_);
        fp::require(!rankings_||(!unroll_&&mode!=Mode::WeakestPrecondition),"ranking proof requires summarized forward paths");
        if(rankings_)fp::bounded(rankings_->size()<=b_.limits().nodes,"ranking annotation limit");
        if(mode!=Mode::WeakestPrecondition){
            Path start;start.condition.insert(p_.precondition);
            for(const auto& v:p_.variables)start.store.emplace(v,v);
            plan_.exits=execute(p_.code,std::move(start),{},1);
            for(const auto& path:plan_.exits)add(Origin::Postcondition,{},"postcondition",path,value(p_.postcondition,path));
        }
        if(mode==Mode::WeakestPrecondition||mode==Mode::Both){
            // Reuse the backward VC generator. It is independent of the
            // forward substitution/havoc implementation above.
            auto l=b_.limits();l.steps-=b_.used();
            for(auto& vc:logics::VCGenerator(theory_,l).generate(p_.precondition,p_.code,p_.postcondition)){
                count_judgment(vc.judgment);byte_count(vc.role.size());
                plan_.obligations.push_back({Origin::WeakestPrecondition,{},vc.role,{},false,std::move(vc.judgment)});
            }
        }
        fp::require(!rankings_||seen_ranks_.size()==rankings_->size(),"ranking for nonexistent loop");
        return std::move(plan_);
    }
};
}
inline Plan plan(const fp::Theory& t,const Program& p,Mode mode=Mode::Both,fp::Limits limits={},
                 std::size_t unroll=0){
    detail::validate_mode(mode,unroll,limits);
    return detail::Executor(t,p,limits,mode==Mode::BoundedPaths?std::optional<std::size_t>(unroll):std::nullopt).run(mode);
}

// Concrete witness producer and independent replay.
enum class Outcome {Normal,PreconditionFalse,AssertionFailure,PostconditionFailure,Exhausted,Invalid};
struct Execution {
    Outcome outcome=Outcome::Invalid;
    fp::Values state;
    std::vector<Step> trace;
};
struct Witness {
    fp::Values input;
    Execution execution;
};
namespace detail {
class Concrete {
    const Program& program_;
    fp::Budget& b_;
    std::size_t fuel_;
    std::size_t trace_bytes_=0;
    Execution result_;
    bool condition(const fp::Term& p){return !fp::evaluate(p,result_.state,b_).is_zero();}
    void check_fuel(){
        b_.tick();fp::bounded(fuel_!=0,"concrete command fuel exhausted");--fuel_;
    }
    void event(const Location& location,Event e){
        b_.tick();fp::bounded(result_.trace.size()<b_.limits().nodes,"concrete trace length limit");
        const auto remaining=b_.limits().bytes-trace_bytes_;
        fp::bounded(sizeof(Event)<=remaining,"concrete trace byte limit");
        trace_bytes_+=sizeof(Event)+location_bytes(location,remaining-sizeof(Event));
        result_.trace.push_back({location,e});
    }
    bool command(const Command& c,const Location& loc,std::size_t depth){
        b_.depth(depth);check_fuel();using K=Command::Kind;
        const auto& t=c.terms();
        switch(c.kind()){
        case K::Skip:return true;
        case K::Assign:{
            event(loc,Event::Assign);auto v=fp::evaluate(t[1],result_.state,b_);
            result_.state.insert_or_assign(t[0],std::move(v));return true;
        }
        case K::Assert:
            event(loc,Event::Assert);
            if(!condition(t[0])){result_.outcome=Outcome::AssertionFailure;return false;}
            return true;
        case K::Sequence:
            for(std::size_t i=0;i<c.children().size();++i)if(!command(c.children()[i],child(loc,i),depth+1))return false;
            return true;
        case K::If:{
            auto yes=condition(t[0]);event(loc,yes?Event::BranchTrue:Event::BranchFalse);
            return command(c.children()[yes?0:1],child(loc,yes?0:1),depth+1);
        }
        case K::While:
            // Invariant is a proof annotation, not an executable assumption.
            for(;;){
                check_fuel();
                if(!condition(t[0])){event(loc,Event::LoopExit);return true;}
                event(loc,Event::LoopEnter);
                if(!command(c.children()[0],child(loc,0),depth+1))return false;
            }
        }
        throw fp::Error("unknown concrete command");
    }
public:
    Concrete(const Program& program,fp::Budget& b,std::size_t fuel):program_(program),b_(b),fuel_(fuel){}
    Execution run(const fp::Values& values){
        fp::require(values.size()==program_.variables.size(),"incomplete or excess input variables");
        for(const auto& var:program_.variables){
            b_.tick();fp::require(values.count(var)!=0,"missing input variable");
            // Reuses exact scalar domain validation before copying inputs.
            (void)fp::evaluate(var,values,b_);
        }
        result_.state=values;
        if(!condition(program_.precondition)){result_.outcome=Outcome::PreconditionFalse;return std::move(result_);}
        if(command(program_.code,{},1))
            result_.outcome=condition(program_.postcondition)?Outcome::Normal:Outcome::PostconditionFailure;
        return std::move(result_);
    }
};
inline bool failure(Outcome o){return o==Outcome::AssertionFailure||o==Outcome::PostconditionFailure;}
}
inline Execution execute(const fp::Theory& t,const Program& p,const fp::Values& input,fp::Limits limits={},std::size_t fuel=10000){
    try{
        fp::Budget b(limits);detail::validate(t,p,b);
        return detail::Concrete(p,b,fuel).run(input);
    }catch(const fp::Error& e){
        return {e.status()==fp::Status::ResourceLimit?Outcome::Exhausted:Outcome::Invalid,{},{}};
    }catch(const std::bad_alloc&){return {Outcome::Exhausted,{},{}};}
}
inline fp::Diagnostic check_witness(const fp::Theory& t,const Program& p,const Witness& w,fp::Limits limits={},std::size_t fuel=10000){
    auto actual=execute(t,p,w.input,limits,fuel);
    if(actual.outcome==Outcome::Exhausted)return {fp::Status::ResourceLimit,"concrete replay exceeded limits",{}};
    if(detail::failure(actual.outcome)&&actual.outcome==w.execution.outcome&&
       actual.state==w.execution.state&&actual.trace==w.execution.trace)
        return {fp::Status::Counterexample,"validated concrete unsafe execution",{}};
    return {fp::Status::Error,"purported witness does not replay",{}};
}

struct Report {
    fp::Status status=fp::Status::Unknown;
    Mode mode=Mode::Both;
    Plan generated;
    std::vector<fp::Certificate> certificates;
    std::optional<Witness> witness;
    std::string detail;
    std::size_t unroll=0;
};
inline fp::Diagnostic check_report(const fp::Theory& t,const Program& p,const Report& r,
                                    Mode mode=Mode::Both,fp::Limits limits={},std::size_t fuel=10000,
                                    std::size_t unroll=0){
    try{
        detail::validate_mode(mode,unroll,limits);
        fp::require(r.mode==mode,"verification mode mismatch");
        fp::require(r.unroll==unroll,"verification iteration bound mismatch");
        if(r.status==fp::Status::Counterexample){
            fp::require(r.certificates.empty()&&r.witness.has_value(),"mixed or missing counterexample evidence");
            return check_witness(t,p,*r.witness,limits,fuel);
        }
        fp::require(r.status==fp::Status::Checked&&!r.witness,"no definitive symbolic proof");
        const auto expected=plan(t,p,mode,limits,unroll);
        fp::require(expected.exits==r.generated.exits&&expected.obligations==r.generated.obligations,"symbolic evidence does not match reconstructed program");
        fp::require(r.certificates.size()==expected.obligations.size(),"missing proof certificates");
        fp::Budget b(limits);
        for(std::size_t i=0;i<r.certificates.size();++i){
            b.tick();const auto& cert=r.certificates[i];
            fp::require(cert.claim==expected.obligations[i].judgment,"proof certificate target mismatch");
            auto l=limits;l.steps-=b.used();auto checked=fp::Kernel().check(t,cert,{},l);
            if(!checked)return checked.diagnostic;
            fp::require(checked.theorem->status()==fp::Status::Checked,"unexpected axiom dependency");
            b.tick(checked.steps);
        }
        return {fp::Status::Checked,mode==Mode::BoundedPaths?
            "replayed exact program obligations (safety, postcondition and iteration bound)":
            "replayed exact program obligations (partial correctness)",{}};
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
namespace detail {
inline fp::Values project_input(const Program& p,const fp::Values& proposed,fp::Budget& budget){
    fp::Values result;
    for(const auto& v:p.variables){
        budget.tick();
        auto it=proposed.find(v);result.emplace(v,it==proposed.end()?fp::Integer(0):it->second);
    }
    return result;
}
// Bounded concrete testing complements proof search; finite domains can
// be enumerated for small bitvectors, Int/Nat probes are incomplete. Even a
// complete run with no witness is never taken as a proof of safety.
inline std::optional<Witness> probe(const fp::Theory& t,const Program& p,
                                    const std::vector<fp::Values>& proposals,
                                    fp::Limits limits,std::size_t fuel){
    fp::Budget b(limits);validate(t,p,b);
    std::size_t tried=0;
    bool exhausted=false;
    auto try_input=[&](const fp::Values& values)->std::optional<Witness>{
        ++tried;b.tick();
        // A per-execution cap prevents a single diverging path from consuming
        // every witness probe; charge actual work for failed runs as well.
        auto local=limits;
        local.steps=std::min(limits.steps-b.used(),std::max<std::size_t>(1,limits.steps/16));
        fp::Budget run_budget(local);
        Execution ex;
        try{
            ex=Concrete(p,run_budget,fuel).run(values);
        }catch(const fp::Error& e){
            exhausted|=e.status()==fp::Status::ResourceLimit;
        }
        b.tick(run_budget.used());
        if(failure(ex.outcome))return Witness{values,std::move(ex)};
        return {};
    };
    for(const auto& a:proposals){
        if(tried==limits.assignments)break;
        if(auto w=try_input(project_input(p,a,b)))return w;
    }
    if(tried==limits.assignments){
        fp::bounded(!exhausted,"concrete witness probe exceeded limits");
        return {};
    }
    std::vector<fp::Term> vars(p.variables.begin(),p.variables.end());
    std::vector<std::vector<fp::Integer>> domains;domains.reserve(vars.size());
    std::size_t cells=0;
    for(const auto& v:vars){
        b.tick();std::vector<fp::Integer> d;
        const auto kind=v.type().kind();
        if(kind==fp::Sort::Bool)d={fp::Integer(0),fp::Integer(1)};
        else if(kind==fp::Sort::Int)d={fp::Integer(-2),fp::Integer(-1),fp::Integer(0),fp::Integer(1),fp::Integer(2)};
        else if(kind==fp::Sort::Nat)d={fp::Integer(0),fp::Integer(1),fp::Integer(2)};
        else if(v.type().width()<=8){
            for(std::size_t n=0;n<(std::size_t(1)<<v.type().width());++n){b.tick();d.emplace_back(static_cast<std::int64_t>(n));}
        }else d={fp::Integer(0),fp::Integer(1),(fp::Integer(1)<<v.type().width())-fp::Integer(1)};
        fp::bounded(d.size()<=limits.nodes-cells,"concrete input-domain storage limit");cells+=d.size();
        domains.push_back(std::move(d));
    }
    std::vector<std::size_t> digits(vars.size(),0);
    while(tried<limits.assignments){
        b.tick();fp::Values values;
        for(std::size_t i=0;i<vars.size();++i){b.tick();values.emplace(vars[i],domains[i][digits[i]]);}
        if(auto w=try_input(values))return w;
        std::size_t i=0;
        for(;i<digits.size();++i){b.tick();if(++digits[i]<domains[i].size())break;digits[i]=0;}
        if(i==digits.size())break;
    }
    fp::bounded(!exhausted,"concrete witness probe exceeded limits");
    return {};
}
}
inline Report verify(const fp::Theory& t,const Program& p,const solvers::Engine& engine=solvers::Engine::standard(),
                      Mode mode=Mode::Both,fp::Limits limits={},std::size_t fuel=10000,
                      std::size_t unroll=0){
    Report r;r.mode=mode;r.unroll=unroll;
    try{
        r.generated=plan(t,p,mode,limits,unroll);
        auto local=limits;local.steps=limits.steps/std::max<std::size_t>(1,r.generated.obligations.size());
        bool proved=true,limited=false;
        std::vector<fp::Values> proposals;
        for(const auto& ob:r.generated.obligations){
            const auto v=engine.solve(t,ob.judgment,{},local);
            if(v.certificate&&v.certificate->claim==ob.judgment)r.certificates.push_back(*v.certificate);
            else{
                proved=false;
                limited|=v.status==fp::Status::ResourceLimit;
                if(v.status==fp::Status::Counterexample)proposals.push_back(v.counterexample);
            }
        }
        if(proved){
            r.status=fp::Status::Checked;
            auto checked=check_report(t,p,r,mode,limits,fuel,unroll);
            r.status=checked.status;r.detail=checked.message;
            if(r.status!=fp::Status::Checked)r.certificates.clear();
            return r;
        }
        r.certificates.clear();
        try{
            if(auto w=detail::probe(t,p,proposals,limits,fuel)){
                if(check_witness(t,p,*w,limits,fuel).status==fp::Status::Counterexample){
                    r.witness=std::move(w);r.status=fp::Status::Counterexample;r.detail="actual unsafe execution";return r;
                }
            }
        }catch(const fp::Error& e){limited|=e.status()==fp::Status::ResourceLimit;}
        r.status=limited?fp::Status::ResourceLimit:fp::Status::Unknown;
        r.detail="unproved obligations; no validated concrete counterexample";
        return r;
    }catch(const fp::Error& e){r.status=e.status();r.detail=e.what();r.certificates.clear();return r;}
    catch(const std::bad_alloc&){r.status=fp::Status::ResourceLimit;r.detail="allocation failure";r.certificates.clear();return r;}
}
}
