#pragma once
#include "Tactic.hpp"
namespace Firestone::proof {
// Exact Fourier-Motzkin elimination on the real relaxation of integer
// inequalities. Carries the nonnegative integer combination of source rows.
// Failure to find a certificate is not satisfiability.
inline std::optional<std::vector<Integer>> find_linear_weights(const Judgment& j,Budget& budget){
    if(j.conclusion.op()==Op::Equal){
        const auto& a=j.conclusion.args()[0];const auto& b=j.conclusion.args()[1];
        require(a.type()==Type::integer()&&b.type()==Type::integer(),"linear equality requires Int");
        auto left=find_linear_weights({j.assumptions,binary(Op::Le,a,b)},budget);
        if(!left)return {};
        auto right=find_linear_weights({j.assumptions,binary(Op::Le,b,a)},budget);
        if(!right)return {};
        bounded(left->size()<=budget.limits().nodes&&right->size()<=budget.limits().nodes-left->size(),"linear equality weight limit");
        left->insert(left->end(),right->begin(),right->end());return left;
    }
    struct Row {Affine affine;std::vector<Integer> weights;};
    auto initial=linear_rows(j,budget);auto n=initial.size();
    bounded(n<=budget.limits().nodes&&(!n||n<=1000000/n),"linear search matrix limit");
    std::set<Term> variables;std::vector<Row> rows;
    for(std::size_t i=0;i<n;++i){
        for(const auto& term:initial[i].coefficients)variables.insert(term.first);
        std::vector<Integer> weights(n);weights[i]=Integer(1);
        rows.push_back({std::move(initial[i]),std::move(weights)});
    }
    const auto contradiction=[&]()->std::optional<std::vector<Integer>>{
        for(const auto& row:rows)if(row.affine.coefficients.empty()&&row.affine.constant.sign()>0)return row.weights;
        return {};
    };
    if(auto w=contradiction())return w;
    const auto coefficient=[](const Affine& form,const Term& v){
        auto i=form.coefficients.find(v);return i==form.coefficients.end()?Integer(0):i->second;
    };
    const auto max_rows=std::min(budget.limits().nodes,n?1000000/n:budget.limits().nodes);
    for(const auto& v:variables){
        std::vector<const Row*> pos,neg;std::vector<Row> next;
        for(const auto& r:rows){
            budget.tick();auto s=coefficient(r.affine,v).sign();
            if(s==0)next.push_back(r);else if(s>0)pos.push_back(&r);else neg.push_back(&r);
        }
        bounded(next.size()<=max_rows&&(neg.empty()||pos.size()<=(max_rows-next.size())/neg.size()),"linear elimination row limit");
        for(const auto* p:pos)for(const auto* q:neg){
            auto a=coefficient(p->affine,v),b=-coefficient(q->affine,v);
            budget.tick(n+1);std::vector<Integer> weights(n);
            for(std::size_t i=0;i<n;++i)weights[i]=checked_integer(bounded_product(b,p->weights[i],budget)+bounded_product(a,q->weights[i],budget),budget);
            auto form=sum(scale(p->affine,b,budget),scale(q->affine,a,budget),budget);
            next.push_back({std::move(form),std::move(weights)});
        }
        rows=std::move(next);if(auto w=contradiction())return w;
    }
    return {};
}
inline Tactic linarith(){
    return [](const Theory& t,const Judgment& j,const Policy& p,Limits l)->std::optional<Certificate>{
        try{
            Budget b(l);t.validate(j,b);auto w=find_linear_weights(j,b);
            return w?run_tactic(linear_tactic(std::move(*w)),t,j,p,l):std::nullopt;
        }catch(const Error& e){if(e.status()==Status::ResourceLimit)throw;return {};}
    };
}
}
