#pragma once
#include "simdette/setup/config.hpp"
#include "simdette/setup/detect_arch.hpp"
#include "simdette/core/lane.hpp"
#include "simdette/arch/native/kernels.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace simdette {
namespace detail {
template<class T,class Arch> struct batch_width {
    static_assert(is_simd_compatible_v<T> && !std::is_const_v<T>);
    static constexpr std::size_t bytes=architecture_traits<Arch>::bytes;
    static constexpr std::size_t value=bytes==0 ? 1 : (bytes<sizeof(T)?1:bytes/sizeof(T));
};
template<class T,class Arch>
inline constexpr std::size_t batch_width_v=batch_width<T,Arch>::value;

// Compiler vector types are native-sized values; disabled tags have ordinary
// arrays even when explicitly named. For scalable tags the logical tile
// remains fixed width, not a sizeless C++ member.
#ifdef SIMDETTE_COMPILER_VECTORS
template<class T,std::size_t Bytes> struct compiler_vector {
    typedef T type __attribute__((vector_size(Bytes)));
};
#endif
template<class T,class A>
inline constexpr bool vector_enabled =
#ifdef SIMDETTE_COMPILER_VECTORS
    architecture_traits<A>::compiled && architecture_traits<A>::bytes >= 16
    && !architecture_traits<A>::scalable;
#else
    false;
#endif

template<class T,class A,bool V=vector_enabled<T,A>> struct storage {
    using type=std::conditional_t<std::is_same_v<A,scalar>,T,std::array<T,batch_width_v<T,A>>>;
};
#ifdef SIMDETTE_COMPILER_VECTORS
template<class T,class A> struct storage<T,A,true> {
    using type=typename compiler_vector<T,architecture_traits<A>::bytes>::type;
};
#endif

template<class T> struct comparison_result {using type=T;};
} // namespace detail

// Source-compatible batch<T,Arch> facade. Comparisons continue returning
// batch-valued all-bits masks; batch_mask is an additive typed API.
template<class T,class Arch=default_arch> struct batch {
    using value_type=T;
    using arch_type=Arch;
    static constexpr std::size_t width=detail::batch_width_v<T,Arch>;
    static constexpr std::size_t bytes=width*sizeof(T);
    static constexpr bool compiler_vector=detail::vector_enabled<T,Arch>;
    using register_type=typename detail::storage<T,Arch>::type;
    using array_type=std::array<T,width>;
    // Keep the public value member and native-register constructor.
    alignas(bytes<=64?bytes:64) register_type value{};

    batch() noexcept=default;
    explicit batch(T v) noexcept {array_type a{};a.fill(v);value=std::bit_cast<register_type>(a);}
    explicit batch(T const* p) noexcept {std::memcpy(&value,p,bytes);}
    explicit batch(register_type v) noexcept requires (!std::is_same_v<register_type,T>) :value(v){}
    batch(std::initializer_list<T> init) {
        if(init.size()==1){*this=batch(*init.begin());return;}
        if(init.size()>width)throw std::length_error("too many batch lanes");
        array_type a{};std::copy(init.begin(),init.end(),a.begin());value=std::bit_cast<register_type>(a);
    }
    static batch from_array(array_type const& a) noexcept {batch b;b.value=std::bit_cast<register_type>(a);return b;}
    [[nodiscard]] array_type array() const noexcept {return std::bit_cast<array_type>(value);}
    [[nodiscard]] register_type native() const noexcept {return value;}
    // Interop for equal-sized native register types with different element
    // spelling (e.g. wasm v128_t or integer __m128i).
    template<class R> requires (sizeof(R)==bytes && std::is_trivially_copyable_v<R>)
    static batch from_native(R const& r) noexcept {batch b;b.value=std::bit_cast<register_type>(r);return b;}
    template<class R> requires (sizeof(R)==bytes && std::is_trivially_copyable_v<R>)
    [[nodiscard]] R as_native() const noexcept {return std::bit_cast<R>(value);}
    static batch load_aligned(T const* p) noexcept {return batch(p);}
    static batch load_unaligned(T const* p) noexcept {return batch(p);}
    void store_aligned(T* p) const noexcept {std::memcpy(p,&value,bytes);}
    void store_unaligned(T* p) const noexcept {std::memcpy(p,&value,bytes);}
    void to_array(T* p) const noexcept {store_unaligned(p);}
    [[nodiscard]] T extract(std::size_t i) const noexcept {return array()[i];}
    [[nodiscard]] T operator[](std::size_t i) const noexcept {return extract(i);}
    [[nodiscard]] batch insert(std::size_t i,T v)const noexcept {auto a=array();a[i]=v;return from_array(a);}

    template<class F> [[nodiscard]] batch map(F&& f)const noexcept(noexcept(f(T{}))) {
        auto a=array();for(auto& x:a)x=static_cast<T>(f(x));return from_array(a);
    }
    template<class F> [[nodiscard]] batch zip(batch const& b,F&& f)const noexcept(noexcept(f(T{},T{}))) {
        auto a=array(), c=b.array();for(std::size_t i=0;i<width;++i)a[i]=static_cast<T>(f(a[i],c[i]));return from_array(a);
    }
#ifdef SIMDETTE_COMPILER_VECTORS
    template<class F> [[nodiscard]] batch native_unsigned(batch const& b,F f) const noexcept requires(compiler_vector) {
        using U=detail::lane_bits_t<T>;
        using V=typename detail::compiler_vector<U,bytes>::type;
        auto a=std::bit_cast<V>(value),c=std::bit_cast<V>(b.value);
        V r=f(a,c);
        return from_native(r);
    }
#endif
#define SIMD_ARITH(OP,FN) \
    [[nodiscard]] batch operator OP(batch const& b)const noexcept { \
        if constexpr(detail::native::available_type<T,Arch>) { \
            auto a=array(),c=b.array();array_type out{}; \
            if(detail::native::binary<binary_op::FN,T,Arch>(a.data(),c.data(),out.data(),width))return from_array(out); \
        } \
        if constexpr(compiler_vector && std::is_floating_point_v<T>) return batch(value OP b.value); \
        else { SIMD_UNSIGNED_ARITH(OP) return zip(b,detail::FN<T>); } \
    }
#ifdef SIMDETTE_COMPILER_VECTORS
#define SIMD_UNSIGNED_ARITH(OP) if constexpr(compiler_vector && std::integral<T>)return native_unsigned(b,[](auto x,auto y){return x OP y;}); else
#else
#define SIMD_UNSIGNED_ARITH(OP)
#endif
    SIMD_ARITH(+,add)
    SIMD_ARITH(-,sub)
    SIMD_ARITH(*,mul)
#undef SIMD_ARITH
#undef SIMD_UNSIGNED_ARITH
    [[nodiscard]] batch operator/(batch const& b)const noexcept {
        if constexpr(detail::native::available_type<T,Arch>){auto a=array(),c=b.array();array_type out{};
            if(detail::native::binary<binary_op::div,T,Arch>(a.data(),c.data(),out.data(),width))return from_array(out);}
        if constexpr(compiler_vector && std::is_floating_point_v<T>)return batch(value/b.value);
        else return zip(b,detail::div<T>);
    }
    [[nodiscard]] batch operator%(batch const& b)const noexcept requires std::integral<T> {
        if constexpr(detail::native::available_type<T,Arch>){auto a=array(),c=b.array();array_type out{};
            if(detail::native::binary<binary_op::rem,T,Arch>(a.data(),c.data(),out.data(),width))return from_array(out);}
        return zip(b,detail::rem<T>);
    }
#define SIMD_COMPARE(OP,ENUM) \
    [[nodiscard]] batch operator OP(batch const& b)const noexcept { \
        if constexpr(detail::native::available_type<T,Arch>) { \
            auto a=array(),c=b.array();array_type out{}; \
            if(detail::native::compare<compare_op::ENUM,T,Arch>(a.data(),c.data(),out.data(),width))return from_array(out); \
        } \
        if constexpr(compiler_vector && !std::is_same_v<Arch,altivec> && !std::is_same_v<Arch,vsx>) {return from_native(value OP b.value);} \
        else return zip(b,[](T x,T y){return detail::truth<T>(x OP y);}); \
    }
    SIMD_COMPARE(==,eq)
    SIMD_COMPARE(!=,ne)
    SIMD_COMPARE(<,lt)
    SIMD_COMPARE(<=,le)
    SIMD_COMPARE(>,gt)
    SIMD_COMPARE(>=,ge)
#undef SIMD_COMPARE
#ifdef SIMDETTE_COMPILER_VECTORS
#define SIMD_NATIVE_BITS(OP) if constexpr(compiler_vector)return native_unsigned(b,[](auto x,auto y){return x OP y;});else
#else
#define SIMD_NATIVE_BITS(OP)
#endif
#define SIMD_BITWISE(OP,ENUM) \
    [[nodiscard]] batch operator OP(batch const& b)const noexcept { \
        if constexpr(detail::native::available_type<T,Arch>) { \
            auto a=array(),c=b.array();array_type out{}; \
            if(detail::native::binary<binary_op::ENUM,T,Arch>(a.data(),c.data(),out.data(),width))return from_array(out); \
        } \
        SIMD_NATIVE_BITS(OP) return zip(b,[](T a,T c){return detail::from_bits<T>(static_cast<detail::lane_bits_t<T>>(detail::bits(a) OP detail::bits(c)));}); \
    }
    SIMD_BITWISE(&,bit_and)
    SIMD_BITWISE(|,bit_or)
    SIMD_BITWISE(^,bit_xor)
#undef SIMD_BITWISE
#undef SIMD_NATIVE_BITS
    [[nodiscard]] batch operator~()const noexcept{return *this ^ batch(detail::truth<T>(true));}
    [[nodiscard]] batch operator!()const noexcept{return *this == batch(T{});}
    [[nodiscard]] batch operator&&(batch const& b)const noexcept {return (*this != batch(T{})) & (b != batch(T{}));}
    [[nodiscard]] batch operator||(batch const& b)const noexcept {return (*this != batch(T{})) | (b != batch(T{}));}
    [[nodiscard]] batch operator+()const noexcept{return *this;}
    [[nodiscard]] batch operator-()const noexcept {
        if constexpr(std::floating_point<T>){
            using U=detail::lane_bits_t<T>;
            return *this ^ batch(detail::from_bits<T>(static_cast<U>(U(1)<<(sizeof(T)*8-1))));
        } else return batch(T{})-*this;
    }
    [[nodiscard]] batch operator<<(unsigned n)const noexcept requires std::integral<T>{return map([n](T v){return detail::shift_left(v,n);});}
    [[nodiscard]] batch operator>>(unsigned n)const noexcept requires std::integral<T>{return map([n](T v){return detail::shift_right(v,n);});}
#define SIMD_ASSIGN(OP) batch& operator OP##=(batch const& b) noexcept {return *this=*this OP b;}
    SIMD_ASSIGN(+)
    SIMD_ASSIGN(-)
    SIMD_ASSIGN(*)
    SIMD_ASSIGN(/)
    SIMD_ASSIGN(&)
    SIMD_ASSIGN(|)
    SIMD_ASSIGN(^)
#undef SIMD_ASSIGN
    batch& operator%=(batch const& b) noexcept requires std::integral<T>{return *this=*this%b;}
    batch& operator<<=(unsigned n) noexcept requires std::integral<T>{return *this=*this<<n;}
    batch& operator>>=(unsigned n) noexcept requires std::integral<T>{return *this=*this>>n;}
    [[nodiscard]] T reduce_add()const noexcept{T r{};for(T v:array())r=detail::add(r,v);return r;}
    [[nodiscard]] T reduce_min()const noexcept{auto a=array();return *std::min_element(a.begin(),a.end());}
    [[nodiscard]] T reduce_max()const noexcept{auto a=array();return *std::max_element(a.begin(),a.end());}
    [[nodiscard]] bool all()const noexcept{for(auto v:array())if(v==T{})return false;return true;}
    [[nodiscard]] bool any()const noexcept{for(auto v:array())if(v!=T{})return true;return false;}
};
} // namespace simdette
