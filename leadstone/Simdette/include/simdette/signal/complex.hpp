#pragma once
#include "simdette/math/extended.hpp"
#include <complex>
#include <span>
namespace simdette {
template<std::floating_point T,class A=default_arch> struct complex_batch {
    using B=batch<T,A>;
    B real{},imag{};
    [[nodiscard]] static complex_batch load(std::span<const std::complex<T>> s)noexcept{
        typename B::array_type r{},i{};for(std::size_t j=0;j<std::min(s.size(),B::width);++j){r[j]=s[j].real();i[j]=s[j].imag();}
        return {B::from_array(r),B::from_array(i)};
    }
    std::size_t store(std::span<std::complex<T>> dst)const noexcept{
        auto r=real.array(),i=imag.array();auto n=std::min(dst.size(),B::width);
        for(std::size_t j=0;j<n;++j)dst[j]={r[j],i[j]};
        return n;
    }
    [[nodiscard]] complex_batch operator+(complex_batch x)const noexcept{return {real+x.real,imag+x.imag};}
    [[nodiscard]] complex_batch operator-(complex_batch x)const noexcept{return {real-x.real,imag-x.imag};}
    [[nodiscard]] complex_batch operator*(complex_batch x)const noexcept{return {real*x.real-imag*x.imag,real*x.imag+imag*x.real};}
    [[nodiscard]] complex_batch operator/(complex_batch x)const noexcept{
        // Scalar std::complex is used deliberately for stable division with
        // extreme exponents and platform-consistent exceptional values.
        auto ar=real.array(),ai=imag.array(),br=x.real.array(),bi=x.imag.array();
        for(std::size_t j=0;j<B::width;++j){auto q=std::complex<T>(ar[j],ai[j])/std::complex<T>(br[j],bi[j]);ar[j]=q.real();ai[j]=q.imag();}
        return {B::from_array(ar),B::from_array(ai)};
    }
    [[nodiscard]] complex_batch conjugate()const noexcept{return {real,-imag};}
    [[nodiscard]] B norm()const noexcept{return real*real+imag*imag;}
    [[nodiscard]] B magnitude()const noexcept{return simdette::hypot(real,imag);}
};
template<std::floating_point T,class A=default_arch> [[nodiscard]] T dot(std::span<const T> a,std::span<const T> b) {
    if(a.size()!=b.size())throw std::invalid_argument("dot sizes differ");
    using B=batch<T,A>;B acc(T{});std::size_t i=0;
    for(;a.size()-i>=B::width;i+=B::width)acc+=B::load_unaligned(a.data()+i)*B::load_unaligned(b.data()+i);
    T s=acc.reduce_add();for(;i<a.size();++i)s+=a[i]*b[i];
    return s;
}
// Valid convolution; coefficients are represented in reverse order (FIR
// correlation convention). Buffers may not overlap.
template<std::floating_point T,class A=default_arch> bool fir_valid(std::span<const T> input,std::span<const T> taps,std::span<T> out){
    if(taps.empty()||input.size()<taps.size()||out.size()!=input.size()-taps.size()+1)return false;
    for(std::size_t i=0;i<out.size();++i)out[i]=dot<T,A>(input.subspan(i,taps.size()),taps);
    return true;
}
} // namespace simdette
