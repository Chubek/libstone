#include "simdette/simdette.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <random>
#include <span>
#include <vector>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif

using namespace simdette;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::cerr<<"FAIL line "<<__LINE__<<": " #__VA_ARGS__ "\n";std::abort();}}while(false)
static std::mt19937_64 random_bits(0x73696d6465747465ULL);
static std::size_t native_calls=0;

template<class T> T random_lane() {
    if constexpr(std::integral<T>)return std::bit_cast<T>(static_cast<std::make_unsigned_t<T>>(random_bits()));
    else return static_cast<T>(static_cast<int>(random_bits()%2001)-1000)/T(16);
}
template<class T> bool equal_bits_or_nan(T a,T b) {
    if constexpr(std::floating_point<T>){if(std::isnan(a)&&std::isnan(b))return true;}
    return detail::bits(a)==detail::bits(b);
}
template<binary_op Op,class T,class A>
void binary_case(std::span<const T> x,std::span<const T> y) {
    const auto n=x.size();
    std::vector<T> dest(n+2,T(93)),native(n+2,T(93)),inplace(x.begin(),x.end());
    auto expected=[&](std::size_t i){return detail::native::scalar_binary<Op>(x[i],y[i]);};
    bool used=detail::native::binary<Op,T,A>(x.data(),y.data(),native.data()+1,n);
    CHECK(used==native_binary_available<Op,T,A>);
    if(used){
        ++native_calls;for(std::size_t i=0;i<n;++i)CHECK(equal_bits_or_nan(native[i+1],expected(i)));
        CHECK(native.front()==T(93)&&native.back()==T(93));
    }else{
        for(auto v:native)CHECK(v==T(93)); // unsupported operation wrote nothing
    }
    CHECK(scalable_binary<Op,T,A>(x,y,std::span<T>(dest).subspan(1,n)));
    for(std::size_t i=0;i<n;++i)CHECK(equal_bits_or_nan(dest[i+1],expected(i)));
    CHECK(dest.front()==T(93)&&dest.back()==T(93));
    CHECK(scalable_binary<Op,T,A>(std::span<const T>(inplace),y,inplace));
    for(std::size_t i=0;i<n;++i)CHECK(equal_bits_or_nan(inplace[i],expected(i)));
}
template<compare_op Op,class T,class A>
void compare_case(std::span<const T> x,std::span<const T> y) {
    auto n=x.size();std::vector<T> out(n+2,T(17));
    CHECK(scalable_compare<Op,T,A>(x,y,std::span<T>(out).subspan(1,n)));
    if(native_range_available<T,A>)++native_calls;
    CHECK(out.front()==T(17)&&out.back()==T(17));
    for(std::size_t i=0;i<n;++i) {
        auto expected=detail::native::scalar_compare<Op>(x[i],y[i]);
        CHECK(detail::bits(out[i+1])==(expected?std::numeric_limits<detail::lane_bits_t<T>>::max():0));
    }
}
template<class T,class A> void typed() {
#if defined(SIMDETTE_REQUIRE_NATIVE)
    CHECK(native_range_available<T,A>);
#endif
    std::size_t w=native_lanes<T,A>();
    // Exercise exact boundaries and multiple hardware VLs; the sizes are
    // calculated on the target, not hardcoded to 128 bits.
    const std::array<std::size_t,8> sizes{0,1,w-1,w,w+1,2*w-1,2*w,3*w+5};
    for(auto n:sizes){
        std::vector<T> a(n),b(n),c(n);
        for(std::size_t i=0;i<n;++i){a[i]=random_lane<T>();b[i]=random_lane<T>();c[i]=random_lane<T>();}
        if(n>0){a[0]=std::numeric_limits<T>::lowest();b[0]=T(-1);}
        if(n>1){a[1]=std::numeric_limits<T>::max();b[1]=T(1);}
        if(n>2){a[2]=T(1);b[2]=T(0);}
        if constexpr(std::floating_point<T>){
            if(n>3){a[3]=T(-0.0);b[3]=T(0.0);}
            if(n>4){a[4]=std::numeric_limits<T>::quiet_NaN();b[4]=T(2);}
            if(n>5){a[5]=T(2);b[5]=std::numeric_limits<T>::quiet_NaN();}
            if(n>6){a[6]=std::numeric_limits<T>::infinity();b[6]=T(-1);}
        }
        auto x=std::span<const T>(a),y=std::span<const T>(b);
#define BINARY(OP) binary_case<binary_op::OP,T,A>(x,y)
        BINARY(add);BINARY(sub);BINARY(mul);BINARY(div);BINARY(min);BINARY(max);
        BINARY(bit_and);BINARY(bit_or);BINARY(bit_xor);
        if constexpr(std::integral<T>){BINARY(rem);BINARY(sat_add);BINARY(sat_sub);}
#undef BINARY
#define CMP(OP) compare_case<compare_op::OP,T,A>(x,y)
        CMP(eq);CMP(ne);CMP(lt);CMP(le);CMP(gt);CMP(ge);
#undef CMP
        // Explicit native FMA and reduction on finite values.
        if constexpr(std::floating_point<T>){
            for(std::size_t i=0;i<n;++i){a[i]=T(static_cast<int>(i%7)-3)/T(8);b[i]=T(i%5)/T(4);c[i]=T(i%3)/T(2);}
            std::vector<T> out(n);CHECK(scalable_fma<T,A>(a,b,c,out));
            for(std::size_t i=0;i<n;++i)CHECK(equal_bits_or_nan(out[i],std::fma(a[i],b[i],c[i])));
            T exact{};for(T t:a)exact+=t;CHECK(scalable_sum_fast<T,A>(a)==exact);
        } else {
            T expected{};for(T t:a)expected=detail::add(expected,t);CHECK(scalable_sum_fast<T,A>(a)==expected);
        }
        // Compaction must be stable, capacity checked, support exact in-place.
        std::vector<T> source(n);for(std::size_t i=0;i<n;++i)source[i]=i%3?T(7):T(12);
        auto matches=static_cast<std::size_t>(std::count(source.begin(),source.end(),T(7)));
        const auto cap=matches/2;std::vector<T> packed(cap+2,T(91));
        auto r=scalable_filter_equal<T,A>(source,T(7),std::span<T>(packed).subspan(1,cap));
        CHECK(r.matched==matches&&r.written==cap&&packed.front()==T(91)&&packed.back()==T(91));
        for(std::size_t i=0;i<cap;++i)CHECK(packed[i+1]==T(7));
        auto in_place=scalable_filter_equal<T,A>(std::span<const T>(source),T(7),source);
        CHECK(in_place.matched==matches&&in_place.written==matches);
        for(std::size_t j=0;j<matches;++j)CHECK(source[j]==T(7));
    }
    // Mismatched lengths must not write.
    const std::array<T,1> one{T(1)};std::array<T,2> bad{T(9),T(9)};
    CHECK(!scalable_add<T,A>(one,one,bad)&&bad[0]==T(9)&&bad[1]==T(9));
}
template<class T,class U,class A=default_arch> void indexed_tests(){
    const std::size_t n=3*native_lanes<T,A>()+3;
    std::vector<T> reference(n),out(n+2,T(99));std::vector<U> ix(n),valid(n+2,U(23));
    for(std::size_t j=0;j<n;++j){reference[j]=static_cast<T>(j+1);ix[j]=static_cast<U>(n-1-j);}
    ix[0]=std::numeric_limits<U>::max();ix[n-1]=static_cast<U>(n);
    auto r=gather_indexed<T,U,A>(reference,ix,std::span<T>(out).subspan(1,n),T(-17),std::span<U>(valid).subspan(1,n));
    CHECK(r.sizes_match&&r.accessed==n-2&&out.front()==T(99)&&out.back()==T(99));
    CHECK(valid.front()==U(23)&&valid.back()==U(23));
    for(std::size_t j=0;j<n;++j){
        CHECK(out[j+1]==(ix[j]<n?reference[ix[j]]:T(-17)));
        CHECK(valid[j+1]==(ix[j]<n?std::numeric_limits<U>::max():U(0)));
    }
    std::vector<T> dst(n,T(0));
    auto sc=scatter_indexed<T,U,A>(dst,ix,reference,scatter_policy::unique_indices);
    CHECK(sc.sizes_match&&sc.accessed==n-2);
    for(std::size_t j=1;j<n-1;++j)CHECK(dst[ix[j]]==reference[j]);
    // Duplicate indices span multiple hardware VLs; ordered last lane wins.
    std::fill(ix.begin(),ix.end(),U(0));std::fill(dst.begin(),dst.end(),T{});
    sc=scatter_indexed<T,U,A>(dst,ix,reference);
    CHECK(sc.sizes_match&&sc.accessed==n&&dst[0]==reference.back());
    if constexpr(detail::native::indexed_available<T,U,A>){
        std::size_t accessed=0;
        CHECK(detail::native::indexed_gather<T,U,A>(reference.data(),n,ix.data(),n,T{},out.data()+1,valid.data()+1,accessed)&&accessed==n);
        ++native_calls;
        for(std::size_t j=0;j<n;++j)CHECK(out[j+1]==reference[0]);
    }
    CHECK(!gather_indexed<T,U,A>(reference,ix,std::span<T>(out).first(1)).sizes_match);
}
static void byte_tests(){
    std::size_t w=native_lanes<std::uint8_t>();std::vector<std::uint8_t> v(3*w+7);
    for(auto& x:v)x=static_cast<std::uint8_t>(random_bits());
    for(std::size_t i=0;i<v.size();++i)v[i]=(i%7==3?42:v[i]);
    for(std::size_t n=0;n<=v.size();++n){
        auto s=std::span<const std::uint8_t>(v).first(n);auto first=std::find(s.begin(),s.end(),42);
        auto count=std::count(s.begin(),s.end(),42);
        CHECK(data::find_byte(s,42)==static_cast<std::size_t>(first-s.begin()));
        CHECK(data::count_byte(s,42)==static_cast<std::size_t>(count));
        CHECK(runtime::find_byte(s,42)==static_cast<std::size_t>(first-s.begin()));
        CHECK(runtime::count_byte(s,42)==static_cast<std::size_t>(count));
    }
    [[maybe_unused]] auto f=runtime::features();
#if defined(__linux__) && defined(__aarch64__)
    CHECK(f.runtime_detected&&f.asimd);
#elif defined(__linux__) && defined(__riscv) && defined(SIMDETTE_REQUIRE_NATIVE)
    CHECK(f.runtime_detected&&f.rvv);
#endif
    auto chosen=runtime::choose();
#if defined(SIMDETTE_NATIVE_SVE)
    CHECK(chosen==runtime::backend::sve);
#elif defined(SIMDETTE_NATIVE_NEON64)
    CHECK(chosen==runtime::backend::neon);
#elif defined(SIMDETTE_NATIVE_RVV)
    CHECK(chosen==runtime::backend::rvv);
#endif
    auto str=std::string_view("123456789");
    std::span<const std::uint8_t> bytes(reinterpret_cast<const std::uint8_t*>(str.data()),str.size());
    CHECK(runtime::crc32c(bytes)==0xe3069283u);
    std::cout<<"Runtime backend="<<static_cast<int>(chosen)<<" vector_bytes="<<native_vector_bytes<default_arch>()<<"\n";
}
#if defined(__unix__) || defined(__APPLE__)
template<class T> void guarded(){
    const auto page=static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    void* raw=mmap(nullptr,2*page,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(raw!=MAP_FAILED);auto p=static_cast<std::byte*>(raw);
    CHECK(mprotect(p+page,page,PROT_NONE)==0);
    T* last=reinterpret_cast<T*>(p+page-sizeof(T));*last=T(5);
    std::span<T> one(last,1);std::span<const T> src(last,1);
    CHECK(scalable_add<T>(src,src,one)&&*last==T(10));
    CHECK(scalable_compare<compare_op::eq,T>(src,src,one)&&detail::bits(*last)==std::numeric_limits<detail::lane_bits_t<T>>::max());
    *last=T(5);auto r=scalable_filter_equal<T>(src,T(5),one);CHECK(r.written==1&&r.matched==1&&*last==T(5));
    if constexpr(std::floating_point<T>){CHECK(scalable_fma<T>(src,src,src,one)&&*last==T(30));}
    if constexpr(sizeof(T)>=4){
        using U=detail::lane_bits_t<T>;std::array<U,2> ix{0,1},valid{};std::array<T,2> out{},vals{T(7),T(8)};
        *last=T(4);auto g=gather_indexed<T,U>(src,ix,out,T(-1),valid);CHECK(g.accessed==1&&out[0]==T(4)&&out[1]==T(-1)&&valid[1]==0);
        auto sc=scatter_indexed<T,U>(one,ix,vals,scatter_policy::unique_indices);CHECK(sc.accessed==1&&*last==T(7));
    }
    CHECK(munmap(raw,2*page)==0);
}
#endif
int main(){
    using A=default_arch;
    typed<std::int8_t,A>();typed<std::uint8_t,A>();typed<std::int16_t,A>();typed<std::uint16_t,A>();
    typed<std::int32_t,A>();typed<std::uint32_t,A>();typed<std::int64_t,A>();typed<std::uint64_t,A>();
    typed<float,A>();typed<double,A>();byte_tests();
    indexed_tests<std::int32_t,std::uint32_t>();indexed_tests<std::uint32_t,std::uint32_t>();
    indexed_tests<float,std::uint32_t>();indexed_tests<std::int64_t,std::uint64_t>();
    indexed_tests<std::uint64_t,std::uint64_t>();indexed_tests<double,std::uint64_t>();
#if defined(__unix__) || defined(__APPLE__)
    guarded<std::uint8_t>();guarded<std::int64_t>();guarded<float>();guarded<double>();
#endif
    std::cout<<"All 10 types passed native range tests; native calls verified="<<native_calls
             <<" arch="<<architecture_traits<A>::name<<"\n";
#if defined(SIMDETTE_REQUIRE_NATIVE)
    CHECK(native_calls>100);
#endif
}
