#pragma once
#include "simdette/core/convert.hpp"
#include "simdette/core/masked_memory.hpp"
#include <cstdint>
#include <span>
namespace simdette::image {
struct rgba8 {std::uint8_t r,g,b,a;};
template<class A=default_arch> struct rgba_batch {
    using B=batch<std::uint8_t,A>; B r{},g{},b{},a{};
    static rgba_batch load(std::span<const rgba8> src)noexcept{
        typename B::array_type r{},g{},b{},a{};
        for(std::size_t i=0;i<std::min(B::width,src.size());++i){r[i]=src[i].r;g[i]=src[i].g;b[i]=src[i].b;a[i]=src[i].a;}
        return {B::from_array(r),B::from_array(g),B::from_array(b),B::from_array(a)};
    }
    std::size_t store(std::span<rgba8> dst)const noexcept{
        auto rr=r.array(),gg=g.array(),bb=b.array(),aa=a.array();auto n=std::min(B::width,dst.size());
        for(std::size_t i=0;i<n;++i)dst[i]={rr[i],gg[i],bb[i],aa[i]};
        return n;
    }
    // Straight alpha composite over an opaque background. Rounded /255.
    [[nodiscard]] rgba_batch over_opaque(rgba_batch bg)const noexcept{
        auto aa=a.array();auto blend=[&aa](B foreground,B background){
            auto f=foreground.array(),b=background.array();
            for(std::size_t i=0;i<B::width;++i)f[i]=static_cast<std::uint8_t>((unsigned(f[i])*aa[i]+unsigned(b[i])*(255-aa[i])+127)/255);
            return B::from_array(f);
        };
        return {blend(r,bg.r),blend(g,bg.g),blend(b,bg.b),B(std::uint8_t(255))};
    }
    // Integer Rec. 601 luma approximation, rounded.
    [[nodiscard]] B luma()const noexcept{
        auto rr=r.array(),gg=g.array(),bb=b.array();
        for(std::size_t i=0;i<B::width;++i)rr[i]=static_cast<std::uint8_t>((77u*rr[i]+150u*gg[i]+29u*bb[i]+128)>>8);
        return B::from_array(rr);
    }
};
} // namespace simdette::image
