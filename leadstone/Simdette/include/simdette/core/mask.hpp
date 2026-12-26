#pragma once
#include "simdette/core/batch.hpp"
#include <array>
#include <bit>
#include <cstdint>

namespace simdette {
template<class T,class A=default_arch> class batch_mask {
public:
    using batch_type=batch<T,A>;
    static constexpr std::size_t width=batch_type::width;
    using words_type=std::array<std::uint64_t,(width+63)/64>;
private:
    batch_type bits_{};
    struct canonical_tag{};
    explicit batch_mask(batch_type b,canonical_tag) noexcept:bits_(b){}
public:
    batch_mask()=default;
    explicit batch_mask(bool b)noexcept:bits_(detail::truth<T>(b)){}
    // Treat any numerically nonzero lane as true, including NaNs.
    explicit batch_mask(batch_type b)noexcept:bits_(b!=batch_type(T{})){}
    static batch_mask from_bools(std::array<bool,width> const& a)noexcept {
        typename batch_type::array_type v{};
        for(std::size_t i=0;i<width;++i)v[i]=detail::truth<T>(a[i]);
        return batch_mask(batch_type::from_array(v),canonical_tag{});
    }
    static batch_mask first(std::size_t n)noexcept {
        std::array<bool,width> a{}; for(std::size_t i=0;i<width;++i)a[i]=i<n;
        return from_bools(a);
    }
    static batch_mask from_words(words_type const& words)noexcept {
        std::array<bool,width>a{};for(std::size_t i=0;i<width;++i)a[i]=(words[i/64]>>(i%64))&1;
        return from_bools(a);
    }
    static batch_mask from_bitmask(std::uint64_t w)noexcept requires(width<=64) {
        return from_words(words_type{w});
    }
    [[nodiscard]] batch_type native_mask()const noexcept{return bits_;}
    void to_array(T* dst)const noexcept {bits_.to_array(dst);}
    [[nodiscard]] bool operator[](std::size_t i)const noexcept{return detail::bits(bits_[i])!=0;}
    [[nodiscard]] words_type words()const noexcept {
        words_type w{};auto a=bits_.array();
        for(std::size_t i=0;i<width;++i)if(detail::bits(a[i]))w[i/64]|=std::uint64_t(1)<<(i%64);
        return w;
    }
    [[nodiscard]] std::uint64_t bitmask()const noexcept requires(width<=64){return words()[0];}
    [[nodiscard]] bool any()const noexcept{return bits_.any();}
    [[nodiscard]] bool all()const noexcept{return bits_.all();}
    [[nodiscard]] bool none()const noexcept{return !any();}
    [[nodiscard]] std::size_t count()const noexcept{std::size_t n=0;for(auto w:words())n+=std::popcount(w);return n;}
    [[nodiscard]] std::size_t first_true()const noexcept {
        auto w=words();for(std::size_t i=0;i<w.size();++i)if(w[i])return i*64+std::countr_zero(w[i]);return width;
    }
    [[nodiscard]] std::size_t last_true()const noexcept {
        auto w=words();for(std::size_t i=w.size();i>0;--i)if(w[i-1])return (i-1)*64+63-std::countl_zero(w[i-1]);return width;
    }
    [[nodiscard]] batch_mask operator~()const noexcept{return batch_mask(~bits_,canonical_tag{});}
    [[nodiscard]] batch_mask operator!()const noexcept{return ~*this;}
    [[nodiscard]] batch_mask operator&(batch_mask b)const noexcept{return batch_mask(bits_&b.bits_,canonical_tag{});}
    [[nodiscard]] batch_mask operator|(batch_mask b)const noexcept{return batch_mask(bits_|b.bits_,canonical_tag{});}
    [[nodiscard]] batch_mask operator^(batch_mask b)const noexcept{return batch_mask(bits_^b.bits_,canonical_tag{});}
    batch_mask& operator&=(batch_mask b)noexcept{return *this=*this&b;}
    batch_mask& operator|=(batch_mask b)noexcept{return *this=*this|b;}
    batch_mask& operator^=(batch_mask b)noexcept{return *this=*this^b;}
};
template<class T,class A=default_arch> using mask=batch_mask<T,A>;
#define SIMD_NAMED_COMPARE(NAME,OP) \
template<class T,class A> [[nodiscard]] batch_mask<T,A> NAME(batch<T,A> a,batch<T,A> b)noexcept {return batch_mask<T,A>(a OP b);}
SIMD_NAMED_COMPARE(equal,==)
SIMD_NAMED_COMPARE(not_equal,!=)
SIMD_NAMED_COMPARE(less,<)
SIMD_NAMED_COMPARE(less_equal,<=)
SIMD_NAMED_COMPARE(greater,>)
SIMD_NAMED_COMPARE(greater_equal,>=)
#undef SIMD_NAMED_COMPARE
template<class T,class A> [[nodiscard]] batch<T,A> select(batch_mask<T,A> m,batch<T,A> yes,batch<T,A> no)noexcept {
    auto b=m.native_mask();return (b&yes)|(~b&no);
}
template<class T,class A> [[nodiscard]] batch<T,A> select(batch<T,A> m,batch<T,A> yes,batch<T,A> no)noexcept {
    return select(batch_mask<T,A>(m),yes,no);
}
template<class T,class A> bool all(batch_mask<T,A> m)noexcept{return m.all();}
template<class T,class A> bool any(batch_mask<T,A> m)noexcept{return m.any();}
template<class T,class A> bool none(batch_mask<T,A> m)noexcept{return m.none();}
template<class T,class A> bool all(batch<T,A> b)noexcept{return b.all();}
template<class T,class A> bool any(batch<T,A> b)noexcept{return b.any();}
} // namespace simdette
