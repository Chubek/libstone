#pragma once
#include "Core.hpp"
namespace Firestone::proof {
// Size-change termination for a finite set of call matrices of common
// arity. Unknown is conservative; a strict diagonal in every idempotent
// self-cycle is sufficient. Inputs must be validated by the frontend against
// actual recursive calls. This is NOT a DTT general recursion admission rule.
enum class Change : unsigned char { Unknown, NonIncreasing, Strict };
struct CallMatrix {
    std::size_t caller,callee,arity;
    std::vector<Change> cells; // rows = callee arguments, columns = caller arguments
    friend bool operator<(const CallMatrix& a,const CallMatrix& b){
        if(a.caller!=b.caller)return a.caller<b.caller;
        if(a.callee!=b.callee)return a.callee<b.callee;
        if(a.arity!=b.arity)return a.arity<b.arity;
        return a.cells<b.cells;
    }
};
inline CallMatrix compose(const CallMatrix& a,const CallMatrix& b,Budget& budget){
    // b after a
    require(a.callee==b.caller&&a.arity==b.arity,"size-change composition mismatch");
    auto n=a.arity;bounded(n<=64,"size-change arity limit");
    require(a.cells.size()==n*n&&b.cells.size()==n*n,"size-change matrix shape");
    CallMatrix out{a.caller,b.callee,n,std::vector<Change>(n*n,Change::Unknown)};
    for(std::size_t i=0;i<n;++i)for(std::size_t j=0;j<n;++j)for(std::size_t k=0;k<n;++k){
        budget.tick();auto x=a.cells[k*n+j],y=b.cells[i*n+k];
        require(x<=Change::Strict&&y<=Change::Strict,"invalid size-change relation");
        if(x==Change::Unknown||y==Change::Unknown)continue;
        out.cells[i*n+j]=std::max(out.cells[i*n+j],x==Change::Strict||y==Change::Strict?Change::Strict:Change::NonIncreasing);
    }
    return out;
}
inline Status size_change_termination(const std::vector<CallMatrix>& calls,Limits limits={}){
    Budget b(limits);std::set<CallMatrix> closure;
    try{
        for(const auto& call:calls){
            b.tick();
            bounded(call.arity<=64,"size-change arity limit");
            require(call.cells.size()==call.arity*call.arity,"invalid call matrix");
            for(auto c:call.cells)require(c<=Change::Strict,"invalid size-change relation");
            if(!calls.empty())require(call.arity==calls.front().arity,"mixed call arities");
            if(closure.insert(call).second)bounded(closure.size()<=limits.nodes,"size-change closure limit");
        }
        bool changed=true;
        while(changed){
            changed=false;std::vector<CallMatrix> snapshot(closure.begin(),closure.end());
            for(const auto& a:snapshot)for(const auto& c:snapshot){
                b.tick();if(a.callee!=c.caller)continue;
                if(closure.insert(compose(a,c,b)).second){bounded(closure.size()<=limits.nodes,"size-change closure limit");changed=true;}
            }
        }
        for(const auto& m:closure)if(m.caller==m.callee){
            auto square=compose(m,m,b);
            if(square.cells!=m.cells)continue;
            bool strict=false;
            for(std::size_t i=0;i<m.arity;++i)strict|=m.cells[i*m.arity+i]==Change::Strict;
            if(!strict)return Status::Unknown;
        }
        return Status::Checked;
    }catch(const Error& e){return e.status();}
}
}
