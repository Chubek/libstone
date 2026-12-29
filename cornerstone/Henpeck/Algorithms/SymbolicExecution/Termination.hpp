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
        const auto expected=plan_total(t,p,ranks,limits);
        fp::require(expected.obligations.size()==proofs.size(),"total correctness obligation count mismatch");
        fp::Budget b(limits);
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
        const auto expected=plan_total(t,p,ranks,limits);r.rankings=ranks;
        auto local=limits;local.steps/=std::max<std::size_t>(expected.obligations.size(),1);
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
inline void collect_loops(const Command& c,Location loc,Rankings& ranks,fp::Budget& b,std::size_t depth=1){
    b.tick();b.depth(depth);
    if(c.kind()==Command::Kind::While){fp::bounded(ranks.size()<b.limits().nodes,"loop count limit");ranks.emplace(loc,std::vector<fp::Term>{fp::integer(0)});}
    for(std::size_t i=0;i<c.children().size();++i)collect_loops(c.children()[i],detail::child(loc,i),ranks,b,depth+1);
}
inline bool rank_origin(Origin o){return o==Origin::RankNonnegative||o==Origin::RankDecrease;}
}
// Discover ranks by enumerating signed affine coordinates and ordered
// lexicographic pairs. Every loop is visited structurally, and candidates
// must discharge all paths of one iteration (including nested summaries).
// Affine search is bounded; failure is not a nontermination certificate.
inline TotalReport discover_total(const fp::Theory& t,const Program& p,
        std::size_t candidate_limit=128,const solvers::Engine& engine=solvers::Engine::standard(),fp::Limits limits={}){
    TotalReport r;
    try{
        fp::Budget b(limits);detail::validate(t,p,b);
        Rankings ranks;termination_detail::collect_loops(p.code,{},ranks,b);
        if(ranks.empty())return verify_total(t,p,ranks,engine,limits);
        fp::bounded(candidate_limit>0&&candidate_limit<=limits.nodes,"ranking candidate limit");
        std::vector<fp::Term> vars,scalars;
        for(const auto& v:p.variables)if(v.type()==fp::Type::integer())vars.push_back(v);
        auto add=[&](fp::Term v){b.tick();if(scalars.size()<candidate_limit)scalars.push_back(std::move(v));};
        for(const auto& v:vars){if(scalars.size()==candidate_limit)break;add(v);add(fp::unary(fp::Op::Neg,v));}
        for(const auto& x:vars)for(const auto& y:vars){
            if(scalars.size()==candidate_limit)break;
            if(x!=y){add(fp::binary(fp::Op::Sub,x,y));add(fp::binary(fp::Op::Add,x,y));}
        }
        std::vector<std::vector<fp::Term>> candidates;
        for(const auto& s:scalars)candidates.push_back({s});
        for(const auto& a:scalars)for(const auto& c:scalars){
            if(candidates.size()>=candidate_limit)break;
            if(a!=c)candidates.push_back({a,c});
        }
        const auto count=std::max<std::size_t>(1,candidates.size());
        fp::bounded(ranks.size()<=limits.steps/count,"ranking search budget");
        auto each=limits;each.steps=limits.steps/2/(count*ranks.size()+1);
        bool resource_limited=false;
        for(auto& loop:ranks){
            bool found=false;
            for(const auto& candidate:candidates){
                b.tick();loop.second=candidate;
                // Planning has its own budget. Charge the allocation whether
                // the candidate proves or not.
                auto attempt=each;attempt.steps=std::min(attempt.steps,limits.steps-b.used());
                b.tick(attempt.steps);
                try{
                    auto plan=plan_total(t,p,ranks,attempt);
                    std::size_t n=0;
                    for(const auto& ob:plan.obligations)if(ob.location==loop.first&&termination_detail::rank_origin(ob.origin))++n;
                    fp::require(n>0,"loop has no ranking obligations");
                    auto local=attempt;local.steps/=n;
                    bool valid=true;
                    for(const auto& ob:plan.obligations)if(ob.location==loop.first&&termination_detail::rank_origin(ob.origin)){
                        auto solved=engine.solve(t,ob.judgment,{},local);
                        if(!solved.certificate||solved.certificate->claim!=ob.judgment||!fp::Kernel().check(t,*solved.certificate,{},local)){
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
