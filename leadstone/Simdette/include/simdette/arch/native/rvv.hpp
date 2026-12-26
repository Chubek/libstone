#pragma once
#include "simdette/arch/native/common.hpp"
#if defined(SIMDETTE_ARCH_RVV) && !defined(SIMDETTE_FORCE_PORTABLE) && defined(__riscv_v_intrinsic) && __riscv_v_intrinsic >= 12000
# include <riscv_vector.h>
# define SIMDETTE_NATIVE_RVV 1
# define SIMDETTE_RVV_INTRINSICS 1
namespace simdette::detail::native {
// RVV m1: actual VL is selected on every iteration, not assumed equal to
// VLMAX. All vector types stay local to the function.
#define SIMD_RVV_INT(T,S,B,DIV,REM,MIN,MAX,SADD,SSUB,LT,LE) \
template<binary_op Op> bool rvv_binary(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto x=__riscv_vle##B##_v_##S##m1(a+i,vl),y=__riscv_vle##B##_v_##S##m1(b+i,vl);auto z=x; \
        if constexpr(Op==binary_op::add)z=__riscv_vadd_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::sub)z=__riscv_vsub_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::mul)z=__riscv_vmul_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::div||Op==binary_op::rem){ \
            if constexpr(Op==binary_op::div)z=__riscv_##DIV##_vv_##S##m1(x,y,vl); \
            else z=__riscv_##REM##_vv_##S##m1(x,y,vl); \
            z=__riscv_vmerge_vxm_##S##m1(z,T{},__riscv_vmseq_vx_##S##m1_b##B(y,T{},vl),vl); \
        } else if constexpr(Op==binary_op::bit_and)z=__riscv_vand_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::bit_or)z=__riscv_vor_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::bit_xor)z=__riscv_vxor_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::min)z=__riscv_##MIN##_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::max)z=__riscv_##MAX##_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::sat_add)z=__riscv_##SADD##_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::sat_sub)z=__riscv_##SSUB##_vv_##S##m1(x,y,vl); \
        __riscv_vse##B##_v_##S##m1(out+i,z,vl);i+=vl;}return true;} \
template<compare_op Op> bool rvv_compare(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto x=__riscv_vle##B##_v_##S##m1(a+i,vl),y=__riscv_vle##B##_v_##S##m1(b+i,vl); \
        auto m=__riscv_vmseq_vv_##S##m1_b##B(x,y,vl); \
        if constexpr(Op==compare_op::ne)m=__riscv_vmsne_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::lt)m=__riscv_##LT##_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::le)m=__riscv_##LE##_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::gt)m=__riscv_##LT##_vv_##S##m1_b##B(y,x,vl); \
        else if constexpr(Op==compare_op::ge)m=__riscv_##LE##_vv_##S##m1_b##B(y,x,vl); \
        auto z=__riscv_vmerge_vxm_##S##m1(__riscv_vmv_v_x_##S##m1(T{},vl),truth<T>(true),m,vl); \
        __riscv_vse##B##_v_##S##m1(out+i,z,vl);i+=vl;}return true;}
SIMD_RVV_INT(std::int8_t,i8,8,vdiv,vrem,vmin,vmax,vsadd,vssub,vmslt,vmsle)
SIMD_RVV_INT(std::uint8_t,u8,8,vdivu,vremu,vminu,vmaxu,vsaddu,vssubu,vmsltu,vmsleu)
SIMD_RVV_INT(std::int16_t,i16,16,vdiv,vrem,vmin,vmax,vsadd,vssub,vmslt,vmsle)
SIMD_RVV_INT(std::uint16_t,u16,16,vdivu,vremu,vminu,vmaxu,vsaddu,vssubu,vmsltu,vmsleu)
SIMD_RVV_INT(std::int32_t,i32,32,vdiv,vrem,vmin,vmax,vsadd,vssub,vmslt,vmsle)
SIMD_RVV_INT(std::uint32_t,u32,32,vdivu,vremu,vminu,vmaxu,vsaddu,vssubu,vmsltu,vmsleu)
#if defined(__riscv_v_elen) && __riscv_v_elen >= 64
SIMD_RVV_INT(std::int64_t,i64,64,vdiv,vrem,vmin,vmax,vsadd,vssub,vmslt,vmsle)
SIMD_RVV_INT(std::uint64_t,u64,64,vdivu,vremu,vminu,vmaxu,vsaddu,vssubu,vmsltu,vmsleu)
#endif
#undef SIMD_RVV_INT
#define SIMD_RVV_FP(T,S,B) \
template<binary_op Op> bool rvv_binary(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    if constexpr(!valid_binary<Op,T>||bit_op<T>(Op))return false;else{ \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto x=__riscv_vle##B##_v_##S##m1(a+i,vl),y=__riscv_vle##B##_v_##S##m1(b+i,vl);auto z=x; \
        if constexpr(Op==binary_op::add)z=__riscv_vfadd_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::sub)z=__riscv_vfsub_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::mul)z=__riscv_vfmul_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::div)z=__riscv_vfdiv_vv_##S##m1(x,y,vl); \
        else if constexpr(Op==binary_op::min)z=__riscv_vmerge_vvm_##S##m1(y,x,__riscv_vmflt_vv_##S##m1_b##B(x,y,vl),vl); \
        else if constexpr(Op==binary_op::max)z=__riscv_vmerge_vvm_##S##m1(y,x,__riscv_vmflt_vv_##S##m1_b##B(y,x,vl),vl); \
        __riscv_vse##B##_v_##S##m1(out+i,z,vl);i+=vl;}return true;}} \
template<compare_op Op> bool rvv_compare(const T* a,const T* b,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto x=__riscv_vle##B##_v_##S##m1(a+i,vl),y=__riscv_vle##B##_v_##S##m1(b+i,vl); \
        auto m=__riscv_vmfeq_vv_##S##m1_b##B(x,y,vl); \
        if constexpr(Op==compare_op::ne)m=__riscv_vmfne_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::lt)m=__riscv_vmflt_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::le)m=__riscv_vmfle_vv_##S##m1_b##B(x,y,vl); \
        else if constexpr(Op==compare_op::gt)m=__riscv_vmflt_vv_##S##m1_b##B(y,x,vl); \
        else if constexpr(Op==compare_op::ge)m=__riscv_vmfle_vv_##S##m1_b##B(y,x,vl); \
        auto z=__riscv_vfmerge_vfm_##S##m1(__riscv_vfmv_v_f_##S##m1(T{},vl),truth<T>(true),m,vl); \
        __riscv_vse##B##_v_##S##m1(out+i,z,vl);i+=vl;}return true;} \
inline bool rvv_fma(const T* a,const T* b,const T* c,T* out,std::size_t n)noexcept{ \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto z=__riscv_vfmacc_vv_##S##m1(__riscv_vle##B##_v_##S##m1(c+i,vl),__riscv_vle##B##_v_##S##m1(a+i,vl),__riscv_vle##B##_v_##S##m1(b+i,vl),vl); \
        __riscv_vse##B##_v_##S##m1(out+i,z,vl);i+=vl;}return true;}
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp >= 32
SIMD_RVV_FP(float,f32,32)
#endif
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp >= 64
SIMD_RVV_FP(double,f64,64)
#endif
#undef SIMD_RVV_FP
#define SIMD_RVV_SUM_INT(T,S,B) \
inline bool rvv_sum(const T* a,std::size_t n,T& out)noexcept{ \
    T r{};for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto v=__riscv_vle##B##_v_##S##m1(a+i,vl); \
        auto z=__riscv_vredsum_vs_##S##m1_##S##m1(v,__riscv_vmv_v_x_##S##m1(r,1),vl); \
        r=__riscv_vmv_x_s_##S##m1_##S(z);i+=vl;}out=r;return true;}
SIMD_RVV_SUM_INT(std::int8_t,i8,8)
SIMD_RVV_SUM_INT(std::uint8_t,u8,8)
SIMD_RVV_SUM_INT(std::int16_t,i16,16)
SIMD_RVV_SUM_INT(std::uint16_t,u16,16)
SIMD_RVV_SUM_INT(std::int32_t,i32,32)
SIMD_RVV_SUM_INT(std::uint32_t,u32,32)
#if defined(__riscv_v_elen) && __riscv_v_elen>=64
SIMD_RVV_SUM_INT(std::int64_t,i64,64)
SIMD_RVV_SUM_INT(std::uint64_t,u64,64)
#endif
#undef SIMD_RVV_SUM_INT
#define SIMD_RVV_SUM_FP(T,S,B) \
inline bool rvv_sum(const T* a,std::size_t n,T& out)noexcept{ \
    T r{};for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i); \
        auto v=__riscv_vle##B##_v_##S##m1(a+i,vl); \
        auto z=__riscv_vfredusum_vs_##S##m1_##S##m1(v,__riscv_vfmv_v_f_##S##m1(r,1),vl); \
        r=__riscv_vfmv_f_s_##S##m1_##S(z);i+=vl;}out=r;return true;}
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=32
SIMD_RVV_SUM_FP(float,f32,32)
#endif
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=64
SIMD_RVV_SUM_FP(double,f64,64)
#endif
#undef SIMD_RVV_SUM_FP
#define SIMD_RVV_FILTER(T,S,B,CMP) \
inline bool rvv_filter_equal(const T* a,std::size_t n,T needle,T* out,std::size_t cap,std::size_t& written,std::size_t& matched)noexcept{ \
    written=matched=0;for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i);auto x=__riscv_vle##B##_v_##S##m1(a+i,vl); \
        auto m=__riscv_##CMP##_##S##m1_b##B(x,needle,vl);auto c=__riscv_vcpop_m_b##B(m,vl);matched+=c; \
        auto w=std::min<std::size_t>(c,cap-written);if(w){auto packed=__riscv_vcompress_vm_##S##m1(x,m,vl); \
            __riscv_vse##B##_v_##S##m1(out+written,packed,w);written+=w;}i+=vl;}return true;}
SIMD_RVV_FILTER(std::int8_t,i8,8,vmseq_vx)
SIMD_RVV_FILTER(std::uint8_t,u8,8,vmseq_vx)
SIMD_RVV_FILTER(std::int16_t,i16,16,vmseq_vx)
SIMD_RVV_FILTER(std::uint16_t,u16,16,vmseq_vx)
SIMD_RVV_FILTER(std::int32_t,i32,32,vmseq_vx)
SIMD_RVV_FILTER(std::uint32_t,u32,32,vmseq_vx)
#if defined(__riscv_v_elen) && __riscv_v_elen>=64
SIMD_RVV_FILTER(std::int64_t,i64,64,vmseq_vx)
SIMD_RVV_FILTER(std::uint64_t,u64,64,vmseq_vx)
#endif
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=32
SIMD_RVV_FILTER(float,f32,32,vmfeq_vf)
#endif
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=64
SIMD_RVV_FILTER(double,f64,64,vmfeq_vf)
#endif
#undef SIMD_RVV_FILTER
// RVV indexed instructions consume byte offsets, so reject a source whose
// valid element indices cannot be scaled into the chosen index SEW. That
// case takes the portable path before any write occurs.
#define SIMD_RVV_INDEXED(T,S,U,B,SHIFT,MERGE) \
inline bool rvv_gather(const T* src,std::size_t src_n,const U* ix,std::size_t n,T fill,T* out,U* valid,std::size_t& count)noexcept{ \
    if(!src_n||src_n-1>std::numeric_limits<U>::max()/sizeof(T))return false;count=0; \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i);auto v=__riscv_vle##B##_v_u##B##m1(ix+i,vl); \
        auto m=__riscv_vmsltu_vx_u##B##m1_b##B(v,static_cast<U>(src_n),vl); \
        auto offsets=__riscv_vsll_vx_u##B##m1(v,SHIFT,vl);auto x=__riscv_vluxei##B##_v_##S##m1_m(m,src,offsets,vl); \
        auto missing=__riscv_vmnot_m_b##B(m,vl); \
        __riscv_vse##B##_v_##S##m1(out+i,__riscv_##MERGE##_##S##m1(x,fill,missing,vl),vl); \
        if(valid){auto bits=__riscv_vmerge_vxm_u##B##m1(__riscv_vmv_v_x_u##B##m1(U{},vl),std::numeric_limits<U>::max(),m,vl); \
            __riscv_vse##B##_v_u##B##m1(valid+i,bits,vl);}count+=__riscv_vcpop_m_b##B(m,vl);i+=vl;}return true;} \
inline bool rvv_scatter(T* dst,std::size_t dst_n,const U* ix,const T* values,std::size_t n,bool,std::size_t& count)noexcept{ \
    if(!dst_n||dst_n-1>std::numeric_limits<U>::max()/sizeof(T))return false;count=0; \
    for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e##B##m1(n-i);auto v=__riscv_vle##B##_v_u##B##m1(ix+i,vl); \
        auto m=__riscv_vmsltu_vx_u##B##m1_b##B(v,static_cast<U>(dst_n),vl);auto offsets=__riscv_vsll_vx_u##B##m1(v,SHIFT,vl); \
        __riscv_vsoxei##B##_v_##S##m1_m(m,dst,offsets,__riscv_vle##B##_v_##S##m1(values+i,vl),vl); \
        count+=__riscv_vcpop_m_b##B(m,vl);i+=vl;}return true;}
SIMD_RVV_INDEXED(std::int32_t,i32,std::uint32_t,32,2,vmerge_vxm)
SIMD_RVV_INDEXED(std::uint32_t,u32,std::uint32_t,32,2,vmerge_vxm)
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=32
SIMD_RVV_INDEXED(float,f32,std::uint32_t,32,2,vfmerge_vfm)
#endif
#if defined(__riscv_v_elen) && __riscv_v_elen>=64
SIMD_RVV_INDEXED(std::int64_t,i64,std::uint64_t,64,3,vmerge_vxm)
SIMD_RVV_INDEXED(std::uint64_t,u64,std::uint64_t,64,3,vmerge_vxm)
#endif
#if defined(__riscv_v_elen_fp) && __riscv_v_elen_fp>=64
SIMD_RVV_INDEXED(double,f64,std::uint64_t,64,3,vfmerge_vfm)
#endif
#undef SIMD_RVV_INDEXED
inline std::size_t rvv_bytes(const std::uint8_t* p,std::size_t n,std::uint8_t needle,bool count)noexcept{
    std::size_t total=0;for(std::size_t i=0;i<n;){auto vl=__riscv_vsetvl_e8m1(n-i);
        auto m=__riscv_vmseq_vx_u8m1_b8(__riscv_vle8_v_u8m1(p+i,vl),needle,vl);
        if(count)total+=__riscv_vcpop_m_b8(m,vl);
        else{auto first=__riscv_vfirst_m_b8(m,vl);if(first>=0)return i+static_cast<std::size_t>(first);}
        i+=vl;
    }return count?total:n;
}
} // namespace simdette::detail::native
#endif
