#pragma once
#include "simdette/data/bytes.hpp"
#include <limits>
namespace simdette::data {
// RFC 4648 standard alphabet, required padding; rejects noncanonical pad
// bits and whitespace. Output remains unchanged on validation failure.
[[nodiscard]] inline codec_result base64_encode(std::span<const byte> src,std::span<char> dst)noexcept{
    constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const auto full=src.size()/3,tail=src.size()%3;
    if(full>dst.size()/4 || (tail && full==dst.size()/4))return {codec_status::insufficient_output,0,0};
    std::size_t i=0,o=0;
    for(;src.size()-i>=3;i+=3){
        std::uint32_t x=(std::uint32_t(src[i])<<16)|(std::uint32_t(src[i+1])<<8)|src[i+2];
        dst[o++]=alphabet[(x>>18)&63];dst[o++]=alphabet[(x>>12)&63];dst[o++]=alphabet[(x>>6)&63];dst[o++]=alphabet[x&63];
    }
    if(tail){auto x=std::uint32_t(src[i])<<16;if(tail==2)x|=std::uint32_t(src[i+1])<<8;
        dst[o++]=alphabet[(x>>18)&63];dst[o++]=alphabet[(x>>12)&63];dst[o++]=tail==2?alphabet[(x>>6)&63]:'=';dst[o++]='=';}
    return {codec_status::ok,o,src.size()};
}
[[nodiscard]] constexpr unsigned base64_value(byte c)noexcept {
    return c>='A'&&c<='Z'?c-'A':c>='a'&&c<='z'?c-'a'+26:c>='0'&&c<='9'?c-'0'+52:c=='+'?62:c=='/'?63:256;
}
[[nodiscard]] inline codec_result base64_decode(std::string_view src,std::span<byte> dst)noexcept{
    if(src.empty())return {codec_status::ok,0,0};
    if(src.size()%4)return {codec_status::invalid_input,0,src.size()};
    const unsigned padding=src.back()=='='?(src[src.size()-2]=='='?2:1):0;
    auto length=src.size()/4*3-padding;
    if(length>dst.size())return {codec_status::insufficient_output,0,0};
    for(std::size_t i=0;i<src.size()-padding;++i)if(base64_value(byte(src[i]))>63)return {codec_status::invalid_input,0,i};
    if(padding && (base64_value(byte(src[src.size()-padding-1])) & (padding==2?15u:3u)))return {codec_status::invalid_input,0,src.size()-padding-1};
    std::size_t o=0;
    for(std::size_t i=0;i<src.size();i+=4){
        std::uint32_t x=(base64_value(byte(src[i]))<<18)|(base64_value(byte(src[i+1]))<<12);
        if(src[i+2]!='=')x|=base64_value(byte(src[i+2]))<<6;
        if(src[i+3]!='=')x|=base64_value(byte(src[i+3]));
        dst[o++]=byte(x>>16);if(o<length)dst[o++]=byte(x>>8);if(o<length)dst[o++]=byte(x);
    }
    return {codec_status::ok,o,src.size()};
}
} // namespace simdette::data
