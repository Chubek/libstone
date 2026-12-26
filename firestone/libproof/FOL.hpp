#pragma once
#include "HOL.hpp"
namespace Firestone::proof {
inline bool first_order_sort(const Type& t){return t.kind()!=Sort::Arrow;}
inline bool first_order(const Term& t,Budget& budget){
    budget.tick();
    if(t.op()==Op::Lambda || (is_binder(t.op())&&!first_order_sort(t.binder_type())))return false;
    if(t.op()==Op::Apply){
        // A fully applied named function/predicate, with first-order arguments.
        const Term* head=&t;
        while(head->op()==Op::Apply){
            budget.tick();
            const auto& argument=head->args()[1];
            if(!first_order_sort(argument.type())||!first_order(argument,budget))return false;
            head=&head->args()[0];
        }
        return first_order_sort(t.type())&&head->op()==Op::Constant;
    }
    if(!first_order_sort(t.type()))return false;
    for(const auto& a:t.args())if(!first_order(a,budget))return false;
    return true;
}
inline bool first_order(const Judgment& j,Limits limits={}){
    Budget b(limits);for(const auto& p:j.assumptions)if(!first_order(p,b))return false;return first_order(j.conclusion,b);
}
}
