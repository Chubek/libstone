#pragma once
#include "Linear.hpp"
#include "Rational.hpp"
#include <vector>
#include <set>

namespace weighstone::ccint {
namespace affine_detail {
using Rows=std::vector<std::vector<Rational>>;
inline std::vector<std::size_t> rref(Rows& a,std::size_t columns){
    std::vector<std::size_t> pivots;
    const Rational zero;std::size_t row=0;
    for(std::size_t col=0;col<columns&&row<a.size();++col){
        std::size_t p=row;while(p<a.size()&&a[p][col]==zero)++p;
        if(p==a.size())continue;
        std::swap(a[p],a[row]);const auto pivot=a[row][col];
        for(auto& q:a[row])q=q/pivot;
        for(std::size_t i=0;i<a.size();++i)if(i!=row&&a[i][col]!=zero){
            const auto factor=a[i][col];for(std::size_t j=0;j<a[i].size();++j)a[i][j]=a[i][j]-factor*a[row][j];
        }
        pivots.push_back(col);++row;
    }
    return pivots;
}
inline Rows nullspace(Rows a,std::size_t columns){
    const auto pivots=rref(a,columns);std::set<std::size_t> used(pivots.begin(),pivots.end());Rows basis;
    for(std::size_t free=0;free<columns;++free)if(!used.contains(free)){
        std::vector<Rational> v(columns);v[free]=Rational(BigInt(1));
        for(std::size_t i=0;i<pivots.size();++i)v[pivots[i]]=-a[i][free];
        basis.push_back(std::move(v));
    }
    return basis;
}
}
// Exact rational affine subspaces, safely overapproximating integer values.
// Joins compute the common augmented-row space (affine hull of the union).
class AffineEqualities {
    std::vector<std::string> vars_;
    affine_detail::Rows rows_;
    std::vector<std::size_t> pivots_;
    bool bottom_=false;
    std::vector<Rational> row_for(const LinearExpr& expr,const BigInt& rhs)const{
        std::vector<Rational> row(vars_.size()+1);
        for(const auto&[v,c]:expr.terms()){
            auto it=std::find(vars_.begin(),vars_.end(),v);if(it==vars_.end())throw std::invalid_argument("unknown equality coordinate");
            row[static_cast<std::size_t>(it-vars_.begin())]=Rational(c);
        }
        row.back()=Rational(BigInt(rhs-expr.constant()));return row;
    }
    void canonicalize(){
        if(bottom_)return;
        pivots_=affine_detail::rref(rows_,vars_.size());
        for(std::size_t i=pivots_.size();i<rows_.size();++i)if(rows_[i].back()!=Rational{}){
            bottom_=true;rows_.clear();pivots_.clear();return;
        }
        rows_.resize(pivots_.size());
    }
    void compatible(const AffineEqualities& b)const{if(vars_!=b.vars_)throw std::invalid_argument("affine equality coordinate mismatch");}
public:
    explicit AffineEqualities(std::vector<std::string> vars,std::size_t limit=128):vars_(std::move(vars)){
        if(vars_.size()>limit||vars_.size()>256)throw std::length_error("affine equality variable budget");
        std::set<std::string> seen;for(const auto&v:vars_)if(v.empty()||!seen.insert(v).second)throw std::invalid_argument("invalid affine coordinate");
    }
    bool empty()const{return bottom_;}
    const auto& variables()const{return vars_;}
    const auto& rows()const{return rows_;}
    AffineEqualities& add(const LinearExpr& expr,const BigInt& rhs){
        auto row=row_for(expr,rhs);if(!bottom_){rows_.push_back(std::move(row));canonicalize();}return *this;
    }
    bool implies(const LinearExpr& expr,const BigInt& rhs)const{
        auto row=row_for(expr,rhs);if(bottom_)return true;
        for(std::size_t i=0;i<pivots_.size();++i){
            auto factor=row[pivots_[i]];for(std::size_t j=0;j<row.size();++j)row[j]=row[j]-factor*rows_[i][j];
        }
        return std::all_of(row.begin(),row.end(),[](const auto&x){return x==Rational{};});
    }
    AffineEqualities meet(const AffineEqualities& b)const{
        compatible(b);if(bottom_)return *this;if(b.bottom_)return b;
        auto out=*this;out.rows_.insert(out.rows_.end(),b.rows_.begin(),b.rows_.end());out.canonicalize();return out;
    }
    AffineEqualities join(const AffineEqualities& b)const{
        compatible(b);if(bottom_)return b;if(b.bottom_)return *this;
        AffineEqualities out(vars_,256);const auto a_count=rows_.size(),b_count=b.rows_.size(),columns=a_count+b_count;
        affine_detail::Rows matrix(vars_.size()+1,std::vector<Rational>(columns));
        for(std::size_t i=0;i<matrix.size();++i){
            for(std::size_t j=0;j<a_count;++j)matrix[i][j]=rows_[j][i];
            for(std::size_t j=0;j<b_count;++j)matrix[i][a_count+j]=-b.rows_[j][i];
        }
        for(const auto& combination:affine_detail::nullspace(std::move(matrix),columns)){
            std::vector<Rational> row(vars_.size()+1);
            for(std::size_t i=0;i<a_count;++i)for(std::size_t j=0;j<row.size();++j)row[j]=row[j]+combination[i]*rows_[i][j];
            out.rows_.push_back(std::move(row));
        }
        out.canonicalize();return out;
    }
    // Eliminate v by taking linear combinations with zero v coefficient;
    // retain the coordinate as unconstrained for compatible later joins.
    AffineEqualities forget(const std::string& v)const{
        auto it=std::find(vars_.begin(),vars_.end(),v);if(it==vars_.end())throw std::invalid_argument("unknown affine coordinate");
        if(bottom_)return *this;
        auto out=*this;const auto col=static_cast<std::size_t>(it-vars_.begin());
        std::vector<Rational> equation;for(const auto& row:rows_)equation.push_back(row[col]);
        out.rows_.clear();
        for(const auto& combination:affine_detail::nullspace({equation},rows_.size())){
            std::vector<Rational> row(vars_.size()+1);
            for(std::size_t i=0;i<rows_.size();++i)for(std::size_t j=0;j<row.size();++j)row[j]=row[j]+combination[i]*rows_[i][j];
            out.rows_.push_back(std::move(row));
        }
        out.canonicalize();return out;
    }
    // Exact rational affine assignment x := expression in the old state.
    // If the old x coefficient is nonzero, invert that assignment in every
    // equation. Otherwise eliminate the old coordinate before adding x=e.
    AffineEqualities assign(const std::string& v,const LinearExpr& expr)const{
        auto it=std::find(vars_.begin(),vars_.end(),v);if(it==vars_.end())throw std::invalid_argument("unknown assignment coordinate");
        const auto col=static_cast<std::size_t>(it-vars_.begin());
        const auto mapping=row_for(expr,0);
        if(bottom_)return *this;
        if(mapping[col]==Rational{}){
            auto out=forget(v);out.add(LinearExpr::variable(v)-expr,0);return out;
        }
        auto out=*this;
        for(auto& row:out.rows_){
            auto factor=row[col]/mapping[col];
            for(std::size_t j=0;j<vars_.size();++j)if(j!=col)row[j]=row[j]-factor*mapping[j];
            row[col]=factor;row.back()=row.back()-factor*mapping.back();
        }
        out.canonicalize();return out;
    }
};
}
