#pragma once
#include "Matrix.hpp"
#include <algorithm>
#include <optional>

namespace weighstone::ccint {
using IntegerRows=std::vector<std::vector<BigInt>>;
struct LatticeBudget {std::size_t max_steps=100000,max_dimension=128,max_coefficient_bits=65536;};
enum class LatticeStatus { complete, limit };
inline std::size_t matrix_columns(const IntegerRows& a,std::size_t empty_columns=0){
    auto n=a.empty()?empty_columns:a.front().size();
    for(const auto& row:a)if(row.size()!=n)throw std::invalid_argument("ragged integer matrix");
    return n;
}
inline IntegerRows identity_matrix(std::size_t n){
    IntegerRows out(n,std::vector<BigInt>(n));for(std::size_t i=0;i<n;++i)out[i][i]=1;return out;
}
inline IntegerRows multiply_matrices(const IntegerRows&a,const IntegerRows&b){
    auto ac=matrix_columns(a),bc=matrix_columns(b);
    if(ac!=b.size())throw std::invalid_argument("matrix product shape");
    IntegerRows result(a.size(),std::vector<BigInt>(bc));
    for(std::size_t i=0;i<a.size();++i)for(std::size_t j=0;j<bc;++j)for(std::size_t k=0;k<ac;++k)
        result[i][j]+=a[i][k]*b[k][j];
    return result;
}
struct SmithForm {LatticeStatus status;IntegerRows diagonal,left,right;std::size_t rank=0,steps=0;};
struct HermiteForm {LatticeStatus status;IntegerRows form,left;std::size_t rank=0,steps=0;};
namespace lattice_detail {
inline bool fits(const IntegerRows& a,std::size_t bits){
    for(const auto&r:a)for(const auto&x:r)if(x!=0&&boost::multiprecision::msb(abs(x))>=bits)return false;
    return true;
}
inline void row_add(IntegerRows& a,std::size_t i,std::size_t j,const BigInt& k){
    for(std::size_t c=0;c<a[i].size();++c)a[i][c]+=k*a[j][c];
}
inline void col_add(IntegerRows& a,std::size_t i,std::size_t j,const BigInt& k){for(auto&r:a)r[i]+=k*r[j];}
inline void swap_cols(IntegerRows& a,std::size_t i,std::size_t j){for(auto&r:a)std::swap(r[i],r[j]);}
inline void negate_row(IntegerRows& a,std::size_t i){for(auto& x:a[i])x=-x;}
}
// Construct D=U*A*V using unimodular Euclidean row/column operations.
// Each completed pivot divides the remaining submatrix. On exhaustion
// partial matrices are deliberately not returned as a normal form.
inline SmithForm smith_normal_form(IntegerRows a,LatticeBudget budget={},std::size_t empty_columns=0){
    const auto m=a.size(),n=matrix_columns(a,empty_columns);
    if(m>budget.max_dimension||n>budget.max_dimension)return {LatticeStatus::limit,{},{},{},0,0};
    auto u=identity_matrix(m),v=identity_matrix(n);std::size_t steps=0,k=0;
    auto valid=[&]{return lattice_detail::fits(a,budget.max_coefficient_bits)&&lattice_detail::fits(u,budget.max_coefficient_bits)&&lattice_detail::fits(v,budget.max_coefficient_bits);};
    auto tick=[&]{if(steps==budget.max_steps||!valid())return false;++steps;return true;};
    auto fail=[&]{return SmithForm{LatticeStatus::limit,{},{},{},0,steps};};
    if(!valid())return fail();
    while(k<m&&k<n){
        std::size_t pi=m,pj=n;
        for(std::size_t i=k;i<m&&pi==m;++i)for(std::size_t j=k;j<n;++j)if(a[i][j]!=0){pi=i;pj=j;break;}
        if(pi==m)break;
        if(!tick())return fail();
        std::swap(a[k],a[pi]);std::swap(u[k],u[pi]);lattice_detail::swap_cols(a,k,pj);lattice_detail::swap_cols(v,k,pj);
        for(;;){
            bool again=false;
            for(std::size_t i=k+1;i<m;++i)if(a[i][k]!=0){
                if(!tick())return fail();
                const BigInt q=a[i][k]/a[k][k];lattice_detail::row_add(a,i,k,-q);lattice_detail::row_add(u,i,k,-q);
                if(a[i][k]!=0){std::swap(a[i],a[k]);std::swap(u[i],u[k]);again=true;break;}
            }
            if(again)continue;
            for(std::size_t j=k+1;j<n;++j)if(a[k][j]!=0){
                if(!tick())return fail();
                const BigInt q=a[k][j]/a[k][k];lattice_detail::col_add(a,j,k,-q);lattice_detail::col_add(v,j,k,-q);
                if(a[k][j]!=0){lattice_detail::swap_cols(a,j,k);lattice_detail::swap_cols(v,j,k);again=true;break;}
            }
            if(again)continue;
            for(std::size_t i=k+1;i<m&&!again;++i)for(std::size_t j=k+1;j<n;++j)if(a[i][j]%a[k][k]!=0){
                if(!tick())return fail();
                lattice_detail::row_add(a,k,i,1);lattice_detail::row_add(u,k,i,1);again=true;break;
            }
            if(!again)break;
        }
        if(a[k][k]<0){lattice_detail::negate_row(a,k);lattice_detail::negate_row(u,k);}
        if(!valid())return fail();
        ++k;
    }
    return {LatticeStatus::complete,std::move(a),std::move(u),std::move(v),k,steps};
}
// Row Hermite normal form H=U*A. Pivots positive and increasing in column,
// entries above each pivot reduced to [0,pivot). Zero rows follow pivots.
inline HermiteForm row_hermite_normal_form(IntegerRows a,LatticeBudget budget={}){
    const auto m=a.size(),n=matrix_columns(a);
    if(m>budget.max_dimension||n>budget.max_dimension)return {LatticeStatus::limit,{},{},0,0};
    auto u=identity_matrix(m);std::size_t row=0,steps=0;
    auto valid=[&]{return lattice_detail::fits(a,budget.max_coefficient_bits)&&lattice_detail::fits(u,budget.max_coefficient_bits);};
    auto tick=[&]{if(steps==budget.max_steps||!valid())return false;++steps;return true;};
    auto fail=[&]{return HermiteForm{LatticeStatus::limit,{},{},0,steps};};
    if(!valid())return fail();
    for(std::size_t col=0;col<n&&row<m;++col){
        std::size_t pivot=row;while(pivot<m&&a[pivot][col]==0)++pivot;
        if(pivot==m)continue;
        if(!tick())return fail();
        std::swap(a[pivot],a[row]);std::swap(u[pivot],u[row]);
        for(std::size_t i=row+1;i<m;++i)while(a[i][col]!=0){
            if(!tick())return fail();
            const BigInt q=a[i][col]/a[row][col];lattice_detail::row_add(a,i,row,-q);lattice_detail::row_add(u,i,row,-q);
            if(a[i][col]!=0){std::swap(a[i],a[row]);std::swap(u[i],u[row]);}
        }
        if(a[row][col]<0){lattice_detail::negate_row(a,row);lattice_detail::negate_row(u,row);}
        for(std::size_t i=0;i<row;++i){
            if(!tick())return fail();
            const BigInt q=floor_div(a[i][col],a[row][col]);lattice_detail::row_add(a,i,row,-q);lattice_detail::row_add(u,i,row,-q);
        }
        if(!valid())return fail();
        ++row;
    }
    return {LatticeStatus::complete,std::move(a),std::move(u),row,steps};
}
enum class IntegerSystemStatus{solved,inconsistent,unknown};
struct IntegerSystemSolution{IntegerSystemStatus status;std::vector<BigInt> particular;IntegerRows kernel_basis;};
inline IntegerSystemSolution solve_integer_system(const IntegerRows&a,const std::vector<BigInt>& rhs,LatticeBudget budget={},std::size_t empty_columns=0){
    const auto n=matrix_columns(a,empty_columns);if(a.size()!=rhs.size())throw std::invalid_argument("integer system RHS rank");
    auto snf=smith_normal_form(a,budget,empty_columns);
    if(snf.status!=LatticeStatus::complete)return {IntegerSystemStatus::unknown,{},{}};
    std::vector<BigInt> b(rhs.size()),y(n),x(n);
    for(std::size_t i=0;i<rhs.size();++i)for(std::size_t j=0;j<rhs.size();++j)b[i]+=snf.left[i][j]*rhs[j];
    for(std::size_t i=0;i<b.size();++i){
        if(i>=snf.rank){if(b[i]!=0)return {IntegerSystemStatus::inconsistent,{},{}};}
        else{auto d=snf.diagonal[i][i];if(b[i]%d!=0)return {IntegerSystemStatus::inconsistent,{},{}};y[i]=b[i]/d;}
    }
    IntegerRows basis;
    for(std::size_t i=0;i<n;++i)for(std::size_t j=0;j<n;++j)x[i]+=snf.right[i][j]*y[j];
    for(std::size_t j=snf.rank;j<n;++j){std::vector<BigInt> column(n);for(std::size_t i=0;i<n;++i)column[i]=snf.right[i][j];basis.push_back(std::move(column));}
    return {IntegerSystemStatus::solved,std::move(x),std::move(basis)};
}
}
