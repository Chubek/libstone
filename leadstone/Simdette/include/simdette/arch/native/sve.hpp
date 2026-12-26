#pragma once
#include "simdette/arch/native/common.hpp"
#if defined(SIMDETTE_ARCH_SVE) && !defined(SIMDETTE_FORCE_PORTABLE)
# include <arm_sve.h>
# define SIMDETTE_NATIVE_SVE 1
namespace simdette::detail::native {
// Sizeless SVE registers remain local variables, never members. Every load
// and store is explicitly predicated, including unaligned partial tails.
#define SIMD_SVE_LOOP(T,S,B) \
    std::size_t i=0;for(;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i)); \
    auto x=svld1_##S(pg,a+i),y=svld1_##S(pg,b+i);auto z=x;
#define SIMD_SVE_FINISH(T,S) \
    svst1_##S(pg,out+i,z);i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;
#define SIMD_SVE_INT_COMMON(S) \
    if constexpr(Op==binary_op::add)z=svadd_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::sub)z=svsub_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::mul)z=svmul_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::bit_and)z=svand_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::bit_or)z=svorr_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::bit_xor)z=sveor_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::min)z=svmin_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::max)z=svmax_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::sat_add)z=svqadd_##S(x,y); \
    else if constexpr(Op==binary_op::sat_sub)z=svqsub_##S(x,y);
#define SIMD_SVE_SMALL(T,S,B) \
template<binary_op Op> bool sve_binary(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    if constexpr(Op==binary_op::div||Op==binary_op::rem)return false;else{SIMD_SVE_LOOP(T,S,B) SIMD_SVE_INT_COMMON(S) SIMD_SVE_FINISH(T,S)}}
SIMD_SVE_SMALL(std::int8_t,s8,8)
SIMD_SVE_SMALL(std::uint8_t,u8,8)
SIMD_SVE_SMALL(std::int16_t,s16,16)
SIMD_SVE_SMALL(std::uint16_t,u16,16)
#undef SIMD_SVE_SMALL
#define SIMD_SVE_WIDE(T,S,B) \
template<binary_op Op> bool sve_binary(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    if constexpr(Op==binary_op::rem)return false;else{SIMD_SVE_LOOP(T,S,B) SIMD_SVE_INT_COMMON(S) \
    else if constexpr(Op==binary_op::div){auto nz=svcmpne_n_##S(pg,y,0);z=svdiv_##S##_z(nz,x,y);} \
    SIMD_SVE_FINISH(T,S)}}
SIMD_SVE_WIDE(std::int32_t,s32,32)
SIMD_SVE_WIDE(std::uint32_t,u32,32)
SIMD_SVE_WIDE(std::int64_t,s64,64)
SIMD_SVE_WIDE(std::uint64_t,u64,64)
#undef SIMD_SVE_WIDE
#undef SIMD_SVE_INT_COMMON
#define SIMD_SVE_FP(T,S,B) \
template<binary_op Op> bool sve_binary(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    if constexpr(!valid_binary<Op,T>||bit_op<T>(Op))return false;else{SIMD_SVE_LOOP(T,S,B) \
    if constexpr(Op==binary_op::add)z=svadd_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::sub)z=svsub_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::mul)z=svmul_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::div)z=svdiv_##S##_x(pg,x,y); \
    else if constexpr(Op==binary_op::min)z=svsel_##S(svcmplt_##S(pg,x,y),x,y); \
    else if constexpr(Op==binary_op::max)z=svsel_##S(svcmpgt_##S(pg,x,y),x,y); \
    SIMD_SVE_FINISH(T,S)}} \
inline bool sve_fma(const T* a,const T* b,const T* c,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i)); \
        auto z=svmla_##S##_x(pg,svld1_##S(pg,c+i),svld1_##S(pg,a+i),svld1_##S(pg,b+i)); \
        svst1_##S(pg,out+i,z);i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;}
SIMD_SVE_FP(float,f32,32)
SIMD_SVE_FP(double,f64,64)
#undef SIMD_SVE_FP
#undef SIMD_SVE_LOOP
#undef SIMD_SVE_FINISH
#define SIMD_SVE_CMP(T,S,B) \
template<compare_op Op> bool sve_compare(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i)); \
        auto x=svld1_##S(pg,a+i),y=svld1_##S(pg,b+i);auto m=svcmpeq_##S(pg,x,y); \
        if constexpr(Op==compare_op::ne)m=svcmpne_##S(pg,x,y); \
        else if constexpr(Op==compare_op::lt)m=svcmplt_##S(pg,x,y); \
        else if constexpr(Op==compare_op::le)m=svcmple_##S(pg,x,y); \
        else if constexpr(Op==compare_op::gt)m=svcmpgt_##S(pg,x,y); \
        else if constexpr(Op==compare_op::ge)m=svcmpge_##S(pg,x,y); \
        auto z=svsel_##S(m,svdup_n_##S(truth<T>(true)),svdup_n_##S(T{})); \
        svst1_##S(pg,out+i,z);i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;}
SIMD_SVE_CMP(std::int8_t,s8,8)
SIMD_SVE_CMP(std::uint8_t,u8,8)
SIMD_SVE_CMP(std::int16_t,s16,16)
SIMD_SVE_CMP(std::uint16_t,u16,16)
SIMD_SVE_CMP(std::int32_t,s32,32)
SIMD_SVE_CMP(std::uint32_t,u32,32)
SIMD_SVE_CMP(std::int64_t,s64,64)
SIMD_SVE_CMP(std::uint64_t,u64,64)
SIMD_SVE_CMP(float,f32,32)
SIMD_SVE_CMP(double,f64,64)
#undef SIMD_SVE_CMP
#define SIMD_SVE_SUM(T,S,B) \
inline bool sve_sum(const T* a,std::size_t n,T& out)noexcept{ \
    T r{};for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i)); \
        r=detail::add(r,static_cast<T>(svaddv_##S(pg,svld1_##S(pg,a+i)))); \
        i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}out=r;return true;}
SIMD_SVE_SUM(std::int8_t,s8,8)
SIMD_SVE_SUM(std::uint8_t,u8,8)
SIMD_SVE_SUM(std::int16_t,s16,16)
SIMD_SVE_SUM(std::uint16_t,u16,16)
SIMD_SVE_SUM(std::int32_t,s32,32)
SIMD_SVE_SUM(std::uint32_t,u32,32)
SIMD_SVE_SUM(std::int64_t,s64,64)
SIMD_SVE_SUM(std::uint64_t,u64,64)
SIMD_SVE_SUM(float,f32,32)
SIMD_SVE_SUM(double,f64,64)
#undef SIMD_SVE_SUM
// SVE COMPACT operates on 32/64-bit elements; narrow types use the stable
// portable compression implementation. Count all matches even after capacity.
#define SIMD_SVE_FILTER(T,S,B) \
inline bool sve_filter_equal(const T* a,std::size_t n,T needle,T* out,std::size_t cap,std::size_t& written,std::size_t& matched)noexcept{ \
    written=matched=0;for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i)); \
        auto x=svld1_##S(pg,a+i);auto m=svcmpeq_n_##S(pg,x,needle); \
        auto c=static_cast<std::size_t>(svcntp_b##B(pg,m));matched+=c;auto w=std::min(c,cap-written); \
        if(w){auto store_pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(w));svst1_##S(store_pg,out+written,svcompact_##S(m,x));written+=w;} \
        i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;}
SIMD_SVE_FILTER(std::int32_t,s32,32)
SIMD_SVE_FILTER(std::uint32_t,u32,32)
SIMD_SVE_FILTER(std::int64_t,s64,64)
SIMD_SVE_FILTER(std::uint64_t,u64,64)
SIMD_SVE_FILTER(float,f32,32)
SIMD_SVE_FILTER(double,f64,64)
#undef SIMD_SVE_FILTER
// Element-indexed gathers: predicated invalid addresses are never accessed.
// Scatter requires the caller's unique-index promise (SVE duplicate stores
// are unordered). The public ordered policy uses the reference path.
#define SIMD_SVE_INDEXED(T,S,U,B) \
inline bool sve_gather(const T* src,std::size_t src_n,const U* ix,std::size_t n,T fill,T* out,U* valid,std::size_t& count)noexcept{ \
    if(!src_n)return false;count=0; \
    for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i));auto v=svld1_u##B(pg,ix+i); \
        auto m=src_n>std::numeric_limits<U>::max()?pg:svcmplt_n_u##B(pg,v,static_cast<U>(src_n)); \
        auto x=svld1_gather_u##B##index_##S(m,src,v);svst1_##S(pg,out+i,svsel_##S(m,x,svdup_n_##S(fill))); \
        if(valid)svst1_u##B(pg,valid+i,svsel_u##B(m,svdup_n_u##B(std::numeric_limits<U>::max()),svdup_n_u##B(0))); \
        count+=svcntp_b##B(pg,m);i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;} \
inline bool sve_scatter(T* dst,std::size_t dst_n,const U* ix,const T* values,std::size_t n,bool unique,std::size_t& count)noexcept{ \
    if(!unique||!dst_n)return false;count=0; \
    for(std::size_t i=0;i<n;){auto pg=svwhilelt_b##B(std::uint64_t(0),std::uint64_t(n-i));auto v=svld1_u##B(pg,ix+i); \
        auto m=dst_n>std::numeric_limits<U>::max()?pg:svcmplt_n_u##B(pg,v,static_cast<U>(dst_n)); \
        svst1_scatter_u##B##index_##S(m,dst,v,svld1_##S(pg,values+i)); \
        count+=svcntp_b##B(pg,m);i+=std::min<std::size_t>(svcntb()/sizeof(T),n-i);}return true;}
SIMD_SVE_INDEXED(std::int32_t,s32,std::uint32_t,32)
SIMD_SVE_INDEXED(std::uint32_t,u32,std::uint32_t,32)
SIMD_SVE_INDEXED(float,f32,std::uint32_t,32)
SIMD_SVE_INDEXED(std::int64_t,s64,std::uint64_t,64)
SIMD_SVE_INDEXED(std::uint64_t,u64,std::uint64_t,64)
SIMD_SVE_INDEXED(double,f64,std::uint64_t,64)
#undef SIMD_SVE_INDEXED
inline std::size_t sve_bytes(const std::uint8_t* p,std::size_t n,std::uint8_t needle,bool count)noexcept{
    std::size_t total=0;
    for(std::size_t i=0;i<n;){auto pg=svwhilelt_b8(std::uint64_t(0),std::uint64_t(n-i));
        auto m=svcmpeq_n_u8(pg,svld1_u8(pg,p+i),needle);
        if(count)total+=svcntp_b8(pg,m);
        else if(svptest_any(pg,m))return i+svcntp_b8(pg,svbrkb_b_z(pg,m));
        i+=std::min<std::size_t>(svcntb(),n-i);
    }
    return count?total:n;
}
} // namespace simdette::detail::native
#endif
