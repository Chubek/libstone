#include "simdette/simdette.hpp"
#include <cstdint>
#include <span>
using namespace simdette;
template<class T> void run(T const* a,T const* b,T* out) {
    using B=batch<T>;auto x=B::load_unaligned(a),y=B::load_unaligned(b);
    auto m=less(x,y);select(m,x+y,x*y).store_unaligned(out);
}
extern "C" void simd_u8(const std::uint8_t*a,const std::uint8_t*b,std::uint8_t*c){run(a,b,c);}
extern "C" void simd_i64(const std::int64_t*a,const std::int64_t*b,std::int64_t*c){run(a,b,c);}
extern "C" void simd_f64(const double*a,const double*b,double*c){run(a,b,c);}
extern "C" bool simd_f32(const float*a,const float*b,float*c,std::size_t n){run(a,b,c);return scalable_add<float>({a,n},{b,n},{c,n});}
extern "C" bool simd_u32(const std::uint32_t*a,const std::uint32_t*b,std::uint32_t*c,std::size_t n){run(a,b,c);return scalable_add<std::uint32_t>({a,n},{b,n},{c,n});}
extern "C" std::size_t simd_bytes(const unsigned char*p,std::size_t n){return runtime::count_byte({p,n},'x');}
extern "C" std::size_t simd_native_lanes(){return native_lanes<float>();}
