#pragma once
#include "SymbolicExecution.hpp"
namespace henpeck::algorithms::symbolic_execution {
inline Plan plan_total(const fp::Theory& t,const Program& p,const Rankings& ranks,fp::Limits limits={}){
    return detail::Executor(t,p,limits,{},&ranks).run(Mode::Paths);
}
struct TotalReport {
    fp::Diagnostic diagnostic{fp::Status::Unknown,"unproved total correctness",{}};
    Rankings rankings;
    std::vector<fp::Certificate> certificates;
};
inline fp::Diagnostic check_total(const fp::Theory& t,const Program& p,const Rankings& ranks,
        const std::vector<fp::Certificate>& proofs,fp::Limits limits={}){
    try{
        detail::Executor executor(t,p,limits,{},&ranks);
        const auto expected=executor.run(Mode::Paths);
        fp::require(expected.obligations.size()==proofs.size(),"total correctness obligation count mismatch");
        fp::Budget b(limits);
        b.tick(executor.steps_used());
        for(std::size_t i=0;i<proofs.size();++i){
            b.tick();fp::require(proofs[i].claim==expected.obligations[i].judgment,"total correctness proof target mismatch");
            auto local=limits;local.steps-=b.used();
            auto checked=fp::Kernel().check(t,proofs[i],{},local);
            if(!checked)return checked.diagnostic;
            fp::require(checked.theorem->status()==fp::Status::Checked,"unexpected axiom");
            b.tick(checked.steps);
        }
        return {fp::Status::Checked,"all safety, postcondition and lexicographic loop termination obligations replayed",{}};
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
inline TotalReport verify_total(const fp::Theory& t,const Program& p,const Rankings& ranks,
                                const solvers::Engine& engine=solvers::Engine::standard(),fp::Limits limits={}){
    TotalReport r;
    try{
        detail::Executor executor(t,p,limits,{},&ranks);
        const auto expected=executor.run(Mode::Paths);r.rankings=ranks;
        auto local=limits;
        local.steps=(limits.steps-executor.steps_used())/std::max<std::size_t>(expected.obligations.size(),1);
        for(const auto& ob:expected.obligations){
            auto solution=engine.solve(t,ob.judgment,{},local);
            if(!solution.certificate){r.diagnostic={solution.status==fp::Status::ResourceLimit?solution.status:fp::Status::Unknown,"unproved "+ob.role,{}};r.certificates.clear();return r;}
            r.certificates.push_back(std::move(*solution.certificate));
        }
        r.diagnostic=check_total(t,p,ranks,r.certificates,limits);
        if(r.diagnostic.status!=fp::Status::Checked)r.certificates.clear();
    }catch(const fp::Error& e){r.diagnostic={e.status(),e.what(),{}};r.certificates.clear();}
    catch(const std::bad_alloc&){r.diagnostic={fp::Status::ResourceLimit,"allocation failure",{}};r.certificates.clear();}
    return r;
}
namespace termination_detail {
using Loops=std::map<Location,const Command*>;
inline void collect_loops(const Command& c,Location loc,Loops& loops,fp::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    if(c.kind()==Command::Kind::While){
        fp::bounded(loops.size()<b.limits().nodes,"loop count limit");loops.emplace(loc,&c);
    }
    for(std::size_t i=0;i<c.children().size();++i)collect_loops(c.children()[i],detail::child(loc,i),loops,b,depth+1);
}
inline bool rank_origin(Origin o){return o==Origin::RankNonnegative||o==Origin::RankDecrease;}
inline std::vector<std::vector<fp::Term>> candidates(const Command& loop,const std::vector<fp::Term>& vars,
                                                      std::size_t limit,fp::Budget& b){
    std::vector<fp::Term> scalars;
    std::set<fp::Term> seen;
    std::size_t bytes=0;
    auto add=[&](fp::Term rank){
        b.tick();
        if(scalars.size()==limit||seen.count(rank))return;
        b.depth(rank.depth());
        fp::bounded(rank.key().size()<=b.limits().bytes-bytes,"ranking candidate byte limit");
        bytes+=rank.key().size();seen.insert(rank);scalars.push_back(std::move(rank));
    };
    const auto zero=fp::integer(0);
    auto comparisons=[&](auto&& visit,const fp::Term& condition,bool positive)->void{
        b.tick();
        if(scalars.size()==limit)return;
        const auto op=condition.op();
        const auto& args=condition.args();
        if(op==fp::Op::Not)visit(visit,args[0],!positive);
        else if(op==fp::Op::And||op==fp::Op::Or||op==fp::Op::Imp){
            visit(visit,args[0],op==fp::Op::Imp?!positive:positive);
            visit(visit,args[1],positive);
        }else if((op==fp::Op::Lt||op==fp::Op::Le)&&args[0].type()==fp::Type::integer()){
            const auto& lower=args[positive?0:1];
            const auto& upper=args[positive?1:0];
            if(lower==zero)add(upper);
            else if(upper==zero)add(fp::unary(fp::Op::Neg,lower));
            else add(fp::binary(fp::Op::Sub,upper,lower));
        }
    };
    comparisons(comparisons,loop.terms()[0],true);
    comparisons(comparisons,loop.terms()[1],true);
    for(const auto& v:vars){
        if(scalars.size()==limit)break;
        add(v);add(fp::unary(fp::Op::Neg,v));
    }
    for(const auto& x:vars){
        if(scalars.size()==limit)break;
        for(const auto& y:vars){
            b.tick();
            if(scalars.size()==limit)break;
            if(x!=y){add(fp::binary(fp::Op::Sub,x,y));add(fp::binary(fp::Op::Add,x,y));}
        }
    }
    add(zero); // enough for a loop with an infeasible guard

    // Reserve room for pairs even if the scalar pool itself hits the cap.
    // Visit pairs by the later coordinate's index and try both orders.
    std::vector<std::vector<fp::Term>> out;
    auto scalar_count=std::min(scalars.size(),scalars.size()>1?limit-limit/3:limit);
    for(std::size_t i=0;i<scalar_count;++i)out.push_back({scalars[i]});
    for(std::size_t i=1;i<scalars.size()&&out.size()<limit;++i){
        for(std::size_t j=0;j<i&&out.size()<limit;++j){
            b.tick();out.push_back({scalars[j],scalars[i]});
            if(out.size()<limit)out.push_back({scalars[i],scalars[j]});
        }
    }
    return out;
}
}
// Discover ranks from per-loop comparison distances, signed coordinates and
// ordered lexicographic pairs. Every loop is visited structurally; candidates
// must discharge all paths of one iteration (including nested summaries).
// Search is bounded; failure is not a nontermination certificate.
inline TotalReport discover_total(const fp::Theory& t,const Program& p,
        std::size_t candidate_limit=128,const solvers::Engine& engine=solvers::Engine::standard(),fp::Limits limits={}){
    TotalReport r;
    try{
        fp::Budget b(limits);detail::validate(t,p,b);
        termination_detail::Loops loops;termination_detail::collect_loops(p.code,{},loops,b);
        Rankings ranks;
        for(const auto& loop:loops)ranks.emplace(loop.first,std::vector<fp::Term>{fp::integer(0)});
        if(ranks.empty()){
            limits.steps-=b.used();
            return verify_total(t,p,ranks,engine,limits);
        }
        fp::bounded(candidate_limit>0&&candidate_limit<=limits.nodes,"ranking candidate limit");
        std::vector<fp::Term> vars;
        for(const auto& v:p.variables)if(v.type()==fp::Type::integer())vars.push_back(v);
        for(auto& loop:ranks){
            auto candidates=termination_detail::candidates(*loops.at(loop.first),vars,candidate_limit,b);
            auto each=limits;each.steps=limits.steps/2/ranks.size()/candidates.size();
            fp::bounded(each.steps>0,"ranking search step budget");
            bool found=false,resource_limited=false;
            for(const auto& candidate:candidates){
                b.tick();loop.second=candidate;
                // Planning has its own budget. Charge the allocation whether
                // the candidate proves or not.
                auto attempt=each;attempt.steps=std::min(attempt.steps,limits.steps-b.used());
                b.tick(attempt.steps);
                try{
                    detail::Executor executor(t,p,attempt,{},&ranks);
                    const auto plan=executor.run(Mode::Paths);
                    std::size_t n=0;
                    for(const auto& ob:plan.obligations)if(ob.location==loop.first&&termination_detail::rank_origin(ob.origin))++n;
                    fp::require(n>0,"loop has no ranking obligations");
                    auto local=attempt;local.steps=(attempt.steps-executor.steps_used())/n;
                    bool valid=true;
                    for(const auto& ob:plan.obligations)if(ob.location==loop.first&&termination_detail::rank_origin(ob.origin)){
                        auto solved=engine.solve(t,ob.judgment,{},local);
                        if(!solved.certificate||solved.status!=fp::Status::Checked){
                            resource_limited|=solved.status==fp::Status::ResourceLimit;valid=false;break;
                        }
                    }
                    if(valid){found=true;break;}
                }catch(const fp::Error& e){if(e.status()!=fp::Status::ResourceLimit)throw;resource_limited=true;}
            }
            if(!found){r.diagnostic={resource_limited?fp::Status::ResourceLimit:fp::Status::Unknown,"no checked loop ranking in candidate pool",{}};return r;}
        }
        auto remaining=limits;remaining.steps-=b.used();
        return verify_total(t,p,ranks,engine,remaining);
    }catch(const fp::Error& e){r.diagnostic={e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){r.diagnostic={fp::Status::ResourceLimit,"allocation failure",{}};}
    return r;
}
}
