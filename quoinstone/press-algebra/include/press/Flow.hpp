#pragma once
#include "Sequence.hpp"
#include <map>

namespace press {
struct FlowPolicy{
    PackPolicy packing;
    bool break_glue=true,ragged_last=true,ragged_all=false;
    Q line_cost{1},fitness_transition{100},consecutive_flagged{100};
    std::optional<Dim> max_cross;
    void validate()const{
        packing.validate();require(line_cost>=Q(0)&&fitness_transition>=Q(0)&&consecutive_flagged>=Q(0),"negative flow cost");
        require(!max_cross||*max_cross>=Q(0),"negative cross extent");
    }
};
struct Fragment{
    std::size_t begin=0,end=0; // boundary ordinals, 0 start, n+1 terminal
    std::vector<Atom> atoms;
    Fit witness;
    Box box;
    bool flagged=false;
};
struct Layout{
    std::vector<Fragment> fragments;
    Q cost;
};
namespace detail {
struct Budget{
    std::size_t left;
    void use(std::size_t n=1){bounded(n<=left,"layout work limit");left-=n;}
};
struct Boundary{std::size_t pos;Penalty penalty;};
inline std::vector<Boundary> boundaries(const std::vector<Item>& s,const FlowPolicy& p,Limits l){
    bounded(s.size()<=l.items,"flow item limit");
    std::vector<Boundary> r{{0,{}}};
    for(std::size_t i=0;i<s.size();++i){
        std::optional<Penalty> v;
        if(auto*x=std::get_if<Penalty>(&s[i]))v=*x;
        else if(auto*d=std::get_if<Discretionary>(&s[i])){
            v=d->penalty;
            bounded(d->before.size()<=l.items&&d->after.size()<=l.items&&d->unbroken.size()<=l.items,"discretionary limit");
        }else if(std::holds_alternative<Glue>(s[i])&&p.break_glue)v=Penalty{};
        if(v){v->validate();if(v->kind!=Break::Forbidden)r.push_back({i+1,*v});}
    }
    r.push_back({s.size()+1,{}});return r;
}
inline std::vector<Atom> segment(const std::vector<Item>& s,std::size_t prev,std::size_t next,Limits l,Budget& budget){
    require(prev<next&&next<=s.size()+1,"invalid flow boundaries");
    std::vector<Atom> out;
    auto push=[&](const std::vector<Atom>& v){budget.use(v.size());for(auto& x:v)if(auto* b=std::get_if<Box>(&x)){b->validate(l);budget.use(b->marks.size());budget.use(b->anchors.size());}bounded(v.size()<=l.items-out.size(),"flow material limit");out.insert(out.end(),v.begin(),v.end());};
    if(prev>0){if(auto*d=std::get_if<Discretionary>(&s[prev-1]))push(d->after);}
    for(auto i=prev;i<next-1;++i){
        budget.use();
        if(auto*d=std::get_if<Discretionary>(&s[i])){
            require(d->penalty.kind!=Break::Required,"crossed required discretionary");
            push(d->unbroken);
        }else if(auto*p=std::get_if<Penalty>(&s[i]))require(p->kind!=Break::Required,"crossed required break");
        else if(auto*b=std::get_if<Box>(&s[i]))push({*b});
        else if(auto*g=std::get_if<Glue>(&s[i]))push({*g});
        else push({std::get<Kern>(s[i])});
    }
    if(next<=s.size()){if(auto*d=std::get_if<Discretionary>(&s[next-1]))push(d->before);}
    return out;
}
inline unsigned fitness(const Fit& f){
    if(f.order!=0)return 1;
    if(f.ratio<Q(Integer(-1),Integer(2)))return 0;
    if(f.ratio<=Q(Integer(1),Integer(2)))return 1;
    if(f.ratio<=Q(1))return 2;
    return 3;
}
inline bool has_box(const std::vector<Atom>& a){
    for(auto& x:a)if(std::holds_alternative<Box>(x))return true;
    return false;
}
inline std::optional<Fragment> edge(const std::vector<Item>& s,Axis axis,const Boundary& from,const Boundary& to,
                                    Dim width,const FlowPolicy& p,Limits l,Budget& budget){
    auto a=segment(s,from.pos,to.pos,l,budget);
    const bool end=to.pos==s.size()+1;
    // The final boundary after a forced trailing break may carry no material.
    if(a.empty()&&end)return Fragment{from.pos,to.pos,{},Fit{},Box{},false};
    if(!has_box(a))return std::nullopt;
    auto f=fit(a,axis,{},p.packing,l);
    if(!(p.ragged_all||(end&&p.ragged_last))||f->natural>width)f=fit(a,axis,width,p.packing,l);
    if(!f||f->target<Q(0))return std::nullopt;
    auto box=materialize(a,axis,*f,p.packing,l);
    if(axis==Axis::Block&&box.height+box.depth>width)return std::nullopt;
    if(p.max_cross&&(axis==Axis::Inline?box.height+box.depth:box.width)>*p.max_cross)return std::nullopt;
    return Fragment{from.pos,to.pos,std::move(a),std::move(*f),std::move(box),to.penalty.flagged};
}
struct State{Q cost;std::size_t parent,prior_state;};
inline unsigned state_index(const Fragment& f){return fitness(f.witness)*2+static_cast<unsigned>(f.flagged);}
inline Q transition(const Fragment& f,const Boundary& b,const FlowPolicy&p,std::size_t old){
    if(f.atoms.empty())return Q(0);
    Q c=p.line_cost+f.witness.badness+b.penalty.cost;
    if(old<8){
        unsigned x=static_cast<unsigned>(old/2),y=fitness(f.witness);
        if(x>y+1||y>x+1)c+=p.fitness_transition;
        if(old%2&&f.flagged)c+=p.consecutive_flagged;
    }return c;
}
}
template<Axis A> std::optional<Layout> solve(const Sequence<A>& s,Dim width,FlowPolicy p={},Limits l={}){
    using namespace detail;
    p.validate();require(width>=Q(0),"negative region extent");
    auto bs=boundaries(s.items,p,l);Budget budget{l.work};
    std::vector<std::array<std::optional<State>,9>> dp(bs.size());
    dp[0][8]=State{0,0,8};
    for(std::size_t i=0;i+1<bs.size();++i){
        bool active=false;for(auto& x:dp[i])active|=bool(x);
        if(!active)continue;
        for(std::size_t j=i+1;j<bs.size();++j){
            budget.use();
            auto f=edge(s.items,A,bs[i],bs[j],width,p,l,budget);
            if(f){
                auto k=state_index(*f);
                for(std::size_t h=0;h<9;++h)if(dp[i][h]){
                    auto cost=dp[i][h]->cost+transition(*f,bs[j],p,h);
                    if(!dp[j][k]||cost<dp[j][k]->cost)dp[j][k]=State{cost,i,h};
                }
            }
            if(bs[j].penalty.kind==Break::Required)break;
        }
    }
    std::optional<std::size_t> best;
    for(std::size_t i=0;i<8;++i)if(dp.back()[i]&&(!best||dp.back()[i]->cost<dp.back()[*best]->cost))best=i;
    if(!best)return std::nullopt;
    Layout result;result.cost=dp.back()[*best]->cost;
    std::size_t j=bs.size()-1,h=*best;
    while(j){
        auto v=*dp[j][h];auto f=edge(s.items,A,bs[v.parent],bs[j],width,p,l,budget);
        require(bool(f),"internal flow replay failure");
        if(!f->atoms.empty())result.fragments.push_back(std::move(*f));
        j=v.parent;h=v.prior_state;
    }
    std::reverse(result.fragments.begin(),result.fragments.end());
    return result;
}
// Validate the submitted line/page boundaries, their exact material, fit
// constraints, drawing order and total cost. Optimality is separate.
template<Axis A> bool verify_layout(const Sequence<A>& s,Dim width,const Layout& a,FlowPolicy p={},Limits l={}){
    using namespace detail;
    p.validate();require(width>=Q(0),"negative region extent");
    auto bs=boundaries(s.items,p,l);Budget budget{l.work};
    bounded(a.fragments.size()<=l.items,"layout fragment limit");
    std::size_t i=0,h=8;Q cost;
    for(auto& f:a.fragments){
        if(f.begin!=bs[i].pos||f.end<=f.begin)return false;
        auto j=i+1;
        while(j<bs.size()&&bs[j].pos<f.end){
            if(bs[j].penalty.kind==Break::Required)return false;
            ++j;
        }
        if(j>=bs.size()||bs[j].pos!=f.end)return false;
        auto expected=edge(s.items,A,bs[i],bs[j],width,p,l,budget);
        if(!expected||expected->atoms.empty()||expected->flagged!=f.flagged||!(expected->witness==f.witness)||!(expected->box==f.box))return false;
        // Exact typed material equality (including logical metadata).
        if(expected->atoms.size()!=f.atoms.size())return false;
        for(std::size_t k=0;k<f.atoms.size();++k){
            const auto& x=expected->atoms[k];const auto& y=f.atoms[k];
            if(x.index()!=y.index())return false;
            if(auto*b=std::get_if<Box>(&x)){if(!(*b==std::get<Box>(y)))return false;}
            else if(auto*g=std::get_if<Glue>(&x)){
                auto z=std::get<Glue>(y);if(g->natural!=z.natural||g->stretch!=z.stretch||g->shrink!=z.shrink)return false;
            }else if(std::get<Kern>(x).size!=std::get<Kern>(y).size)return false;
        }
        cost+=transition(f,bs[j],p,h);h=state_index(f);i=j;
    }
    if(i+1<bs.size()){
        for(auto j=i+1;j+1<bs.size();++j)if(bs[j].penalty.kind==Break::Required)return false;
        auto tail=edge(s.items,A,bs[i],bs.back(),width,p,l,budget);
        if(!tail||!tail->atoms.empty())return false;
    }
    return cost==a.cost;
}
template<Axis A> bool verify_optimum(const Sequence<A>& s,Dim width,const Layout& a,FlowPolicy p={},Limits l={}){
    if(!verify_layout(s,width,a,p,l))return false;
    auto optimum=solve(s,width,p,l);return optimum&&optimum->cost==a.cost;
}
}
