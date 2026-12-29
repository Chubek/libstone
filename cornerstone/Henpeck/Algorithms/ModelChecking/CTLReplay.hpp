#pragma once
#include "ModelChecking.hpp"
namespace henpeck::algorithms::model_checking {
// A postorder proof records each subformula's complete truth set. Temporal
// fixpoints additionally record a Kleene sequence from bottom/top. Correct
// endpoints alone are insufficient: they could be the wrong fixed point.
struct CTLRow {States satisfying;std::vector<States> iterations;};
struct CTLEvidence {
    fp::Status status=fp::Status::Unknown;
    std::vector<CTLRow> rows;
    std::string detail;
};
struct CTLInitialResult {
    fp::Diagnostic diagnostic;
    std::optional<State> failing_initial;
};
namespace ctl_detail {
inline std::size_t arity(CTL::Kind kind) {
    using K=CTL::Kind;
    switch(kind){
    case K::Atom: case K::True: return 0;
    case K::Not: case K::EX: case K::AX: case K::EF: case K::AF: case K::EG: case K::AG:
        return 1;
    case K::And: case K::Or: case K::EU: case K::AU: return 2;
    }
    throw fp::Error("invalid CTL kind");
}
class Algebra {
    const Kripke& graph_;
    fp::Budget& b_;
    States all_;
    std::size_t cells_=0;
public:
    Algebra(const Kripke& g,fp::Budget& b):graph_(g),b_(b){
        g.validate(b);for(State s=0;s<g.successors.size();++s){b.tick();all_.insert(s);}
    }
    const States& all()const{return all_;}
    void account(const States& xs){
        fp::require(xs.size()<=all_.size(),"oversized CTL truth set");
        // Include the row itself even for an empty set.
        fp::bounded(cells_<b_.limits().nodes&&xs.size()<=b_.limits().nodes-cells_-1,"CTL proof storage limit");
        b_.tick(xs.size()+1);
        cells_+=xs.size()+1;
    }
    States boolean(const States& a,const States& d,bool join){
        States out;
        for(auto s:all_){b_.tick();if(join?(a.count(s)||d.count(s)):(a.count(s)&&d.count(s)))out.insert(s);}
        return out;
    }
    States neg(const States& x){
        States out;for(auto s:all_){b_.tick();if(!x.count(s))out.insert(s);}return out;
    }
    States pre(const States& x,bool universal){
        States out;
        for(auto s:all_){
            b_.tick();bool v=universal;
            for(auto d:graph_.successors[s]){
                b_.tick();if(bool(x.count(d))!=universal){v=!universal;break;}
            }
            if(v)out.insert(s);
        }
        return out;
    }
    States atom(const std::string& n){
        auto i=graph_.labels.find(n);fp::require(i!=graph_.labels.end(),"undefined CTL atom");b_.tick(i->second.size());return i->second;
    }
    static bool fixed(CTL::Kind k){
        using K=CTL::Kind;
        return k==K::EF||k==K::AF||k==K::EG||k==K::AG||k==K::EU||k==K::AU;
    }
    static bool greatest(CTL::Kind k){return k==CTL::Kind::EG||k==CTL::Kind::AG;}
    States refine(CTL::Kind k,const States& a,const States& d,const States& curr){
        using K=CTL::Kind;
        const bool universal=k==K::AF||k==K::AG||k==K::AU;
        auto p=pre(curr,universal);
        if(k==K::EG||k==K::AG)return boolean(a,p,false);
        if(k==K::EF||k==K::AF)return boolean(a,p,true);
        return boolean(d,boolean(a,p,false),true);
    }
    States direct(const CTL& q,const States& a,const States& d){
        using K=CTL::Kind;
        switch(q.kind()){
        case K::Atom:return atom(q.name());
        case K::True:return all_;
        case K::Not:return neg(a);
        case K::And:return boolean(a,d,false);
        case K::Or:return boolean(a,d,true);
        case K::EX:return pre(a,false);
        case K::AX:return pre(a,true);
        default:throw fp::Error("unexpected CTL nonfixpoint");
        }
    }
};
class Walk {
    fp::Budget& b_;
    Algebra algebra_;
    const std::vector<CTLRow>* submitted_;
    std::size_t index_=0;
    std::vector<CTLRow> generated_;
    States evaluate_row(const CTL& q,const States& a,const States& d){
        if(submitted_){
            fp::require(index_<submitted_->size(),"missing CTL proof row");
            const auto& row=(*submitted_)[index_++];
            algebra_.account(row.satisfying);
            if(!Algebra::fixed(q.kind())){
                fp::require(row.iterations.empty()&&row.satisfying==algebra_.direct(q,a,d),"incorrect CTL truth set");
            }else{
                fp::require(!row.iterations.empty(),"missing fixpoint derivation");
                fp::require(row.iterations.size()-1<=algebra_.all().size(),"too many fixpoint iterations");
                States curr=Algebra::greatest(q.kind())?algebra_.all():States{};
                for(std::size_t i=0;i<row.iterations.size();++i){
                    algebra_.account(row.iterations[i]);
                    fp::require(row.iterations[i]==curr,"incorrect fixpoint iteration");
                    auto next=algebra_.refine(q.kind(),a,d,curr);
                    if(i+1==row.iterations.size())fp::require(next==curr&&row.satisfying==curr,"unstable CTL endpoint");
                    else fp::require(next!=curr,"redundant fixpoint iteration");
                    curr=std::move(next);
                }
            }
            return row.satisfying;
        }
        CTLRow row;
        if(!Algebra::fixed(q.kind()))row.satisfying=algebra_.direct(q,a,d);
        else{
            States curr=Algebra::greatest(q.kind())?algebra_.all():States{};
            for(;;){
                algebra_.account(curr);row.iterations.push_back(curr);
                auto next=algebra_.refine(q.kind(),a,d,curr);
                if(next==curr)break;
                curr=std::move(next);
            }
            row.satisfying=std::move(curr);
        }
        algebra_.account(row.satisfying);auto result=row.satisfying;
        generated_.push_back(std::move(row));return result;
    }
    States visit(const CTL& root){
        struct Frame {
            const CTL* formula;
            std::size_t next=0;
            States left,right;
        };
        std::vector<Frame> pending;
        const auto push=[&](const CTL& q){
            fp::bounded(pending.size()<b_.limits().nodes,"CTL traversal storage limit");
            b_.depth(pending.size()+1);
            b_.tick();
            // CTL's public constructors enforce arity, but moved-from or
            // partially moved trees can still reach this API.
            fp::require(q.args().size()==arity(q.kind()),"invalid CTL arity");
            pending.push_back({&q,0,{},{}});
        };
        push(root);
        for(;;){
            auto& frame=pending.back();
            if(frame.next<frame.formula->args().size()){
                push(frame.formula->args()[frame.next++]);
                continue;
            }
            auto result=evaluate_row(*frame.formula,frame.left,frame.right);
            pending.pop_back();
            if(pending.empty())return result;
            auto& parent=pending.back();
            if(parent.next==1)parent.left=std::move(result);
            else parent.right=std::move(result);
        }
    }
public:
    Walk(const Kripke& g,fp::Budget& b,const std::vector<CTLRow>* submitted=nullptr)
      :b_(b),algebra_(g,b),submitted_(submitted){}
    std::vector<CTLRow> proof(const CTL& q){(void)visit(q);return std::move(generated_);}
    States check(const CTL& q){
        fp::bounded(submitted_->size()<=b_.limits().nodes,"CTL proof row limit");
        auto out=visit(q);
        fp::require(index_==submitted_->size(),"trailing CTL proof rows");
        return out;
    }
};
inline States replay(const Kripke& g,const CTL& q,const CTLEvidence& evidence,fp::Budget& b){
    fp::require(evidence.status==fp::Status::Checked,"no CTL proof");
    return Walk(g,b,&evidence.rows).check(q);
}
}
inline CTLEvidence certify_ctl(const Kripke& g,const CTL& q,fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        auto rows=ctl_detail::Walk(g,b).proof(q);
        (void)ctl_detail::Walk(g,b,&rows).check(q);
        return {fp::Status::Checked,std::move(rows),"replayed finite CTL derivation"};
    }catch(const fp::Error& e){return {e.status(),{},e.what()};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,{},"allocation failure"};}
}
inline fp::Diagnostic check_ctl(const Kripke& g,const CTL& q,const CTLEvidence& evidence,fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        (void)ctl_detail::replay(g,q,evidence,b);
        return {fp::Status::Checked,"checked all CTL nodes and exact fixed-point derivations",{}};
    }catch(const fp::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {fp::Status::ResourceLimit,"allocation failure",{}};}
}
inline CTLInitialResult check_ctl_initial(const Kripke& g,const CTL& q,const CTLEvidence& evidence,
                                         fp::Limits limits={}){
    try{
        fp::Budget b(limits);
        const auto satisfying=ctl_detail::replay(g,q,evidence,b);
        for(auto state:g.initial){
            b.tick();
            if(!satisfying.count(state))
                return {{fp::Status::Counterexample,"CTL formula fails at an initial state",{}},state};
        }
        return {{fp::Status::Checked,"CTL formula holds at every initial state",{}},{}};
    }catch(const fp::Error& e){return {{e.status(),e.what(),{}},{}};}
    catch(const std::bad_alloc&){return {{fp::Status::ResourceLimit,"allocation failure",{}},{}};}
}
}
