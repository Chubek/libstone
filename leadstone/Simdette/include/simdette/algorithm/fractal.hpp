#pragma once
#include "simdette/core/mask.hpp"
#include "simdette/core/convert.hpp"
#include "simdette/core/operators.hpp"
#include <span>
namespace simdette {
template<std::floating_point T,class A=default_arch> auto mandelbrot_iterations(batch<T,A> cr,batch<T,A> ci,unsigned max_iter)noexcept{
    using B=batch<T,A>;using R=rebind_batch_t<std::uint32_t,T,A>;
    B zr(T{}),zi(T{});mask<T,A> active(true);typename R::array_type counts{};
    for(unsigned i=0;i<max_iter&&active.any();++i){
        auto nr=zr*zr-zi*zi+cr,ni=zr*zi*T(2)+ci;
        zr=select(active,nr,B(T{}));zi=select(active,ni,B(T{}));
        auto active_array=active.words();
        for(std::size_t k=0;k<B::width;++k)if((active_array[k/64]>>(k%64))&1)++counts[k];
        // Radius 2 itself is not outside the escape circle: e.g. c=-2
        // remains bounded at z=2 after its first iteration.
        active&=less_equal(zr*zr+zi*zi,B(T(4)));
    }
    return R::from_array(counts);
}
}
