#pragma once
#include "simdette/algorithm/range.hpp"
#include "simdette/core/integer.hpp"
#include <span>
#include <string_view>
#include <array>
#include <cstdint>

namespace simdette::data {
using byte=std::uint8_t;
template<class A> [[nodiscard]] mask<byte,A> in_range(batch<byte,A> x,byte lo,byte hi)noexcept{return greater_equal(x,batch<byte,A>(lo))&less_equal(x,batch<byte,A>(hi));}
template<class A> [[nodiscard]] mask<byte,A> ascii_digit(batch<byte,A> x)noexcept{return in_range(x,'0','9');}
template<class A> [[nodiscard]] mask<byte,A> ascii_alpha(batch<byte,A> x)noexcept{return in_range(x,'A','Z')|in_range(x,'a','z');}
template<class A> [[nodiscard]] mask<byte,A> ascii_space(batch<byte,A> x)noexcept{return equal(x,batch<byte,A>(byte(' ')))|in_range(x,9,13);}
template<class A> [[nodiscard]] mask<byte,A> ascii_hex(batch<byte,A> x)noexcept{return ascii_digit(x)|in_range(x,'A','F')|in_range(x,'a','f');}
template<class A> [[nodiscard]] batch<byte,A> ascii_lower(batch<byte,A> x)noexcept{return select(in_range(x,'A','Z'),x|batch<byte,A>(byte(32)),x);}
template<class A> [[nodiscard]] batch<byte,A> ascii_upper(batch<byte,A> x)noexcept{return select(in_range(x,'a','z'),x&batch<byte,A>(byte(0xdf)),x);}
template<class A=default_arch> [[nodiscard]] std::size_t find_byte(std::span<const byte> text,byte needle)noexcept{
    if constexpr(detail::native::byte_kernel_available<A>)return detail::native::bytes<A>(text.data(),text.size(),needle,false);
    return simdette::find_if<byte,A>(text,[needle](auto x){return equal(x,decltype(x)(needle));});
}
template<class A=default_arch> [[nodiscard]] std::size_t count_byte(std::span<const byte> text,byte needle)noexcept{
    if constexpr(detail::native::byte_kernel_available<A>)return detail::native::bytes<A>(text.data(),text.size(),needle,true);
    return simdette::count_if<byte,A>(text,[needle](auto x){return equal(x,decltype(x)(needle));});
}
template<class A=default_arch> [[nodiscard]] std::size_t find_any(std::span<const byte> text,std::span<const byte> needles)noexcept{
    return simdette::find_if<byte,A>(text,[needles](auto x){using B=decltype(x);mask<byte,typename B::arch_type> m(false);for(byte n:needles)m|=equal(x,B(n));return m;});
}
template<class A=default_arch> [[nodiscard]] bool is_ascii(std::span<const byte> text)noexcept{
    return simdette::find_if<byte,A>(text,[](auto x){return greater(x,decltype(x)(byte(127)));})==text.size();
}
template<class A=default_arch> bool lower(std::span<const byte> src,std::span<byte> dst)noexcept{
    return simdette::transform<byte,A>(src,dst,[](auto x){return ascii_lower(x);});
}
template<class A=default_arch> bool upper(std::span<const byte> src,std::span<byte> dst)noexcept{
    return simdette::transform<byte,A>(src,dst,[](auto x){return ascii_upper(x);});
}
[[nodiscard]] inline std::array<std::size_t,256> histogram(std::span<const byte> data)noexcept{
    std::array<std::size_t,256> h{};for(byte v:data)++h[v];return h;
}
template<std::integral T,class A=default_arch> bool swap_endian(std::span<const T> in,std::span<T> out)noexcept{
    return transform<T,A>(in,out,[](auto b){return byteswap(b);});
}
// Strict RFC 3629 validation. ASCII runs use the vector predicate; non-ASCII
// state machine prevents overlongs, surrogates, truncation and > U+10FFFF.
struct utf8_result {bool valid;std::size_t offset;};
template<class A=default_arch> [[nodiscard]] utf8_result validate_utf8(std::span<const byte> in)noexcept{
    std::size_t i=0;
    while(i<in.size()){
        i+=simdette::find_if<byte,A>(in.subspan(i),[](auto x){return greater(x,decltype(x)(byte(127)));});
        if(i==in.size())break;
        const byte c=in[i];unsigned len=0;byte lo=0x80,hi=0xbf;
        if(c>=0xc2&&c<=0xdf)len=2;
        else if(c>=0xe0&&c<=0xef){len=3;if(c==0xe0)lo=0xa0;if(c==0xed)hi=0x9f;}
        else if(c>=0xf0&&c<=0xf4){len=4;if(c==0xf0)lo=0x90;if(c==0xf4)hi=0x8f;}
        else return {false,i};
        if(in.size()-i<len)return {false,i};
        if(in[i+1]<lo||in[i+1]>hi)return {false,i+1};
        for(unsigned j=2;j<len;++j)if(in[i+j]<0x80||in[i+j]>0xbf)return {false,i+j};
        i+=len;
    }
    return {true,in.size()};
}
enum class codec_status {ok,invalid_input,insufficient_output};
struct codec_result {codec_status status;std::size_t written,offset;};
[[nodiscard]] inline codec_result hex_encode(std::span<const byte> src,std::span<char> dst,bool upper_case=false)noexcept{
    if(src.size()>dst.size()/2)return {codec_status::insufficient_output,0,0};
    const char* alphabet=upper_case?"0123456789ABCDEF":"0123456789abcdef";
    for(std::size_t i=0;i<src.size();++i){dst[2*i]=alphabet[src[i]>>4];dst[2*i+1]=alphabet[src[i]&15];}
    return {codec_status::ok,src.size()*2,src.size()};
}
inline unsigned hex_value(byte c)noexcept{return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:256;}
[[nodiscard]] inline codec_result hex_decode(std::string_view src,std::span<byte> dst)noexcept{
    if(src.size()%2)return {codec_status::invalid_input,0,src.size()-1};
    if(dst.size()<src.size()/2)return {codec_status::insufficient_output,0,0};
    for(std::size_t i=0;i<src.size();++i)if(hex_value(byte(src[i]))>15)return {codec_status::invalid_input,0,i};
    for(std::size_t i=0;i<src.size()/2;++i)dst[i]=byte((hex_value(byte(src[i*2]))<<4)|hex_value(byte(src[i*2+1])));
    return {codec_status::ok,src.size()/2,src.size()};
}
// Portable CRC32C (Castagnoli), incremental finalized CRC interface.
[[nodiscard]] inline std::uint32_t crc32c(std::span<const byte> src,std::uint32_t seed=0)noexcept{
    auto crc=~seed;
    for(byte v:src){crc^=v;for(unsigned i=0;i<8;++i)crc=(crc>>1)^(0x82f63b78u&std::uint32_t(0-(crc&1u)));}
    return ~crc;
}
} // namespace simdette::data
