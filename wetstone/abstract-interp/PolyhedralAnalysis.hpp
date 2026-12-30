#pragma once
#include "Polyhedron.hpp"
#include "../semantic-ir/SemanticIR.hpp"
#include "../utils/SSAValidation.hpp"
#include <queue>
namespace wetstone::ai::poly {
struct AnalysisResult {
    std::map<ir::BlockId,Polyhedron> in,out;
    bool complete=true,approximate=false;
    std::size_t visits=0;
};
inline Form operand_form(const ir::Operand& a){return a.is_constant?Form{}:Form{{a.value,1}};}
inline Rational operand_constant(const ir::Operand& a){return a.is_constant?Rational(std::to_string(a.literal)):Rational(0);}
inline void add_form(Form& dest,const Form& src,const Rational& scale=1){for(const auto& [v,c]:src)dest[v]+=scale*c;}
// Restrict a polyhedron by the true/false result of an integer comparison.
// Nonconvex disequality is conservatively ignored.
inline void assume_comparison(Polyhedron& p,ir::Opcode op,ir::Operand a,ir::Operand b,bool truth){
    using O=ir::Opcode;
    if(!truth)switch(op){case O::Eq:op=O::Ne;break;case O::Ne:op=O::Eq;break;
        case O::Lt:op=O::Ge;break;case O::Le:op=O::Gt;break;case O::Gt:op=O::Le;break;case O::Ge:op=O::Lt;break;default:return;}
    if(op==O::Ne)return;
    if(op==O::Gt||op==O::Ge){std::swap(a,b);op=op==O::Gt?O::Lt:O::Le;}
    auto form=operand_form(a);add_form(form,operand_form(b),-1);
    Rational rhs=operand_constant(b)-operand_constant(a);
    if(op==O::Eq)p.equal(std::move(form),rhs);
    else if(op==O::Lt||op==O::Le)p.add({std::move(form),rhs,op==O::Lt});
}
inline AnalysisResult analyze(const semantic::Function& function,Polyhedron entry=Polyhedron{},
                              std::size_t budget_steps=100000,std::size_t widen_after=3){
    using O=ir::Opcode;
    AnalysisResult result;
    if(!semantic::legacy_compatible(function)){result.complete=false;return result;}
    const auto& f=function.body;ir::verify_ssa(f);
    Budget budget{budget_steps};
    std::queue<ir::BlockId> pending;std::set<ir::BlockId> enqueued;
    auto schedule=[&](auto b){if(enqueued.insert(b).second)pending.push(b);};
    result.in[f.entry]=std::move(entry);schedule(f.entry);
    std::map<ir::BlockId,std::size_t> merges;
    auto assign=[&](Polyhedron& p,Variable x,Form form,Rational c)->bool{
        auto r=p.assign(x,std::move(form),std::move(c),budget);if(!r)return false;p=std::move(*r);return true;};
    auto forget=[&](Polyhedron& p,Variable x)->bool{
        auto r=p.project(x,budget);if(!r)return false;p=std::move(*r);return true;};
    auto edge_phis=[&](Polyhedron& p,ir::BlockId from,ir::BlockId target)->bool{
        std::set<Variable> used=p.variables();for(const auto& [id,t]:function.types)used.insert(id);
        std::vector<std::pair<Variable,Variable>> copies;Variable v=std::numeric_limits<Variable>::max();
        for(const auto& i:f.block(target).instructions)if(i.opcode==O::Phi){
            if(!i.result)return false;
            auto edge=std::find(i.phi_predecessors.begin(),i.phi_predecessors.end(),from);if(edge==i.phi_predecessors.end())return false;
            auto a=i.arguments.at(static_cast<std::size_t>(edge-i.phi_predecessors.begin()));
            while(used.contains(v)){if(v==0)return false;--v;}used.insert(v);
            if(!assign(p,v,operand_form(a),operand_constant(a)))return false;copies.emplace_back(*i.result,v);
        }
        for(auto [dest,tmp]:copies)if(!assign(p,dest,{{tmp,1}},0))return false;
        for(auto [dest,tmp]:copies)if(!forget(p,tmp))return false;
        return true;
    };
    for(const auto& i:f.block(f.entry).instructions)if(i.opcode==O::Phi){result.complete=false;return result;}
    while(!pending.empty()){
        if(!budget.spend()){result.complete=false;break;}++result.visits;
        auto b=pending.front();pending.pop();enqueued.erase(b);auto state=result.in.at(b);
        std::map<ir::ValueId,ir::Instruction> comparisons;
        for(const auto& i:f.block(b).instructions){
            if(!budget.spend()){result.complete=false;return result;}
            if(i.opcode==O::Phi)continue;
            if(i.opcode==O::Assume&&i.arguments.size()==1){
                auto a=i.arguments.front();
                if(a.is_constant){if(!a.literal)state=Polyhedron::bottom();}
                else if(comparisons.contains(a.value)){
                    const auto& cmp=comparisons.at(a.value);
                    assume_comparison(state,cmp.opcode,cmp.arguments[0],cmp.arguments[1],true);
                    state.equal({{a.value,1}},1);
                }else result.approximate=true; // nonzero is not a convex constraint
                continue;
            }
            if(!i.result){if(i.opcode==O::Store||i.opcode==O::Free||i.opcode==O::Call)result.approximate=true;continue;}
            auto dest=*i.result;bool handled=false,ok=true;
            if((i.opcode==O::Constant||i.opcode==O::Copy||i.opcode==O::Neg)&&i.arguments.size()==1){
                auto a=i.arguments[0];auto form=operand_form(a);auto c=operand_constant(a);
                if(i.opcode==O::Neg){for(auto& [x,k]:form)k=-k;c=-c;}
                handled=true;ok=assign(state,dest,std::move(form),c);
            }else if((i.opcode==O::Add||i.opcode==O::Sub)&&i.arguments.size()==2){
                auto a=i.arguments[0],z=i.arguments[1];auto form=operand_form(a);Rational k=i.opcode==O::Add?1:-1;
                add_form(form,operand_form(z),k);handled=true;ok=assign(state,dest,std::move(form),operand_constant(a)+k*operand_constant(z));
            }else if(i.opcode==O::Mul&&i.arguments.size()==2&&(i.arguments[0].is_constant||i.arguments[1].is_constant)){
                auto a=i.arguments[0],z=i.arguments[1];if(!a.is_constant)std::swap(a,z);
                auto k=operand_constant(a);auto form=operand_form(z);for(auto& [x,c]:form)c*=k;
                handled=true;ok=assign(state,dest,std::move(form),k*operand_constant(z));
            }else if(i.opcode>=O::Eq&&i.opcode<=O::Ge&&i.arguments.size()==2){
                handled=true;ok=forget(state,dest);state.add({{{dest,1}},1});state.add({{{dest,-1}},0});comparisons.emplace(dest,i);
            }
            if(!handled){ok=forget(state,dest);if(i.opcode!=O::Input)result.approximate=true;}
            if(!ok){result.complete=false;return result;}
        }
        result.out[b]=state;
        for(auto target:f.successors(b)){
            // Branch may have both edges to the same target: do not restrict
            // that path because the two truth values merge at the target.
            auto next=state;
            const auto& term=f.block(b).instructions.back();
            if(term.opcode==O::Branch&&term.targets[0]!=term.targets[1]){
                bool truth=term.targets[0]==target;auto a=term.arguments[0];
                if(a.is_constant){if(bool(a.literal)!=truth)continue;}
                else if(comparisons.contains(a.value)){
                    const auto& cmp=comparisons.at(a.value);assume_comparison(next,cmp.opcode,cmp.arguments[0],cmp.arguments[1],truth);
                    next.equal({{a.value,1}},truth?1:0);
                }else if(!truth)next.equal({{a.value,1}},0);
            }
            auto impossible=next.empty(budget);if(!impossible){result.complete=false;return result;}if(*impossible)continue;
            if(!edge_phis(next,b,target)){result.complete=false;return result;}
            auto it=result.in.find(target);
            if(it==result.in.end()){result.in.emplace(target,std::move(next));schedule(target);continue;}
            auto covered=next.subset(it->second,budget);if(!covered){result.complete=false;return result;}if(*covered)continue;
            auto joined=it->second.hull(next,budget);if(!joined){result.complete=false;return result;}
            if(++merges[target]>widen_after)*joined=it->second.widen(*joined,budget);
            it->second=std::move(*joined);schedule(target);
        }
    }return result;
}
}
