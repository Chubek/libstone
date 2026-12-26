#pragma once
#include "simdette/core/traits.hpp"
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <type_traits>
#include <utility>
#include <algorithm>
#include <vector>

namespace simdette {
inline constexpr std::size_t Alignment=64;
inline constexpr std::size_t AVX512_Alignment=64;

template<class T,std::size_t Align=Alignment> struct aligned_allocator {
    static_assert(Align>0 && (Align&(Align-1))==0);
    using value_type=T;
    using is_always_equal=std::true_type;
    template<class U> struct rebind {using other=aligned_allocator<U,Align>;};
    static constexpr std::size_t alignment=std::max(Align,alignof(T));
    constexpr aligned_allocator()noexcept=default;
    template<class U> constexpr aligned_allocator(aligned_allocator<U,Align> const&)noexcept{}
    [[nodiscard]] T* allocate(std::size_t n) {
        if(n>std::numeric_limits<std::size_t>::max()/sizeof(T))throw std::bad_array_new_length();
        if(n==0)return nullptr;
        return static_cast<T*>(::operator new(n*sizeof(T),std::align_val_t(alignment)));
    }
    void deallocate(T* p,std::size_t)noexcept{::operator delete(p,std::align_val_t(alignment));}
    template<class U> constexpr bool operator==(aligned_allocator<U,Align>const&)const noexcept{return true;}
};
template<class T,std::size_t A=Alignment> using aligned_vector=std::vector<T,aligned_allocator<T,A>>;

template<class T> [[nodiscard]] T* make_aligned_array(std::size_t count)noexcept {
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>,"raw SIMD allocation requires trivial storage");
    if(!count)return nullptr;
    if(count>std::numeric_limits<std::size_t>::max()/sizeof(T))std::abort();
    void* p=::operator new(sizeof(T)*count,std::align_val_t(aligned_allocator<T>::alignment),std::nothrow);
    if(!p)std::abort();
    return static_cast<T*>(p);
}
template<class T,std::size_t N=1> [[nodiscard]] T* aligned_alloc()noexcept{return make_aligned_array<T>(N);}
template<class T> void aligned_free(T* p)noexcept{::operator delete(p,std::align_val_t(aligned_allocator<T>::alignment));}
template<class T> void free_aligned_array(T* p)noexcept{aligned_free(p);}
template<class T> [[nodiscard]] T load_unaligned(T const* p)noexcept{static_assert(std::is_trivially_copyable_v<T>);T v;std::memcpy(&v,p,sizeof(T));return v;}
template<class T> [[nodiscard]] T load_aligned(T const* p)noexcept{return load_unaligned(p);}
template<class T> void store_unaligned(T* p,T v)noexcept{static_assert(std::is_trivially_copyable_v<T>);std::memcpy(p,&v,sizeof(T));}
template<class T> void store_aligned(T* p,T v)noexcept{store_unaligned(p,v);}
template<class T> void store(T* p,T v)noexcept{store_aligned(p,v);}
template<class T> void memcpy_aligned(T* dst,T const* src,std::size_t count)noexcept {
    if(count>std::numeric_limits<std::size_t>::max()/sizeof(T))std::abort();
    if(count)std::memcpy(dst,src,count*sizeof(T));
}
template<class T> void memset_aligned(T* p,std::size_t count)noexcept {
    if(count>std::numeric_limits<std::size_t>::max()/sizeof(T))std::abort();
    if(count)std::memset(p,0,count*sizeof(T));
}
template<class T> void fill_aligned(T* p,T value,std::size_t count)noexcept {
    if(count)std::fill_n(p,count,value);
}
template<class T> class aligned_array {
    T* data_{};std::size_t size_{};
public:
    aligned_array()noexcept=default;
    explicit aligned_array(std::size_t n)noexcept:data_(make_aligned_array<T>(n)),size_(n){}
    aligned_array(std::size_t n,T value)noexcept:aligned_array(n){fill(value);}
    aligned_array(aligned_array const&)=delete;
    aligned_array& operator=(aligned_array const&)=delete;
    aligned_array(aligned_array&& b)noexcept:data_(std::exchange(b.data_,nullptr)),size_(std::exchange(b.size_,0)){}
    aligned_array& operator=(aligned_array&& b)noexcept{
        if(this!=&b){free_aligned_array(data_);data_=std::exchange(b.data_,nullptr);size_=std::exchange(b.size_,0);}return *this;
    }
    ~aligned_array(){free_aligned_array(data_);}
    [[nodiscard]] T* data()noexcept{return data_;}
    [[nodiscard]] T const* data()const noexcept{return data_;}
    [[nodiscard]] std::size_t size()const noexcept{return size_;}
    [[nodiscard]] bool empty()const noexcept{return !size_;}
    [[nodiscard]] T& operator[](std::size_t i)noexcept{return data_[i];}
    [[nodiscard]] T const& operator[](std::size_t i)const noexcept{return data_[i];}
    void fill(T v)noexcept{fill_aligned(data_,v,size_);}
    void reset()noexcept{fill(T{});} // preserve storage and size
};
namespace detail {
template<class T>struct aligned_storage_size:std::integral_constant<std::size_t,(sizeof(T)+Alignment-1)&~(Alignment-1)>{};
}
} // namespace simdette
