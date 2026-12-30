#pragma once
#include "stdlib_text.hpp"
#include <bit>
#include <vector>
namespace lazuli::stdlib_detail {
// SHA-2 round constants from FIPS 180-4, as used in Millstone mulib-sha.h.
inline constexpr std::array<std::uint32_t,64> sha256_k = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
inline constexpr std::array<std::uint64_t,80> sha512_k = {
0x428a2f98d728ae22ull,
0x7137449123ef65cdull,
0xb5c0fbcfec4d3b2full,
0xe9b5dba58189dbbcull,
0x3956c25bf348b538ull,
0x59f111f1b605d019ull,
0x923f82a4af194f9bull,
0xab1c5ed5da6d8118ull,
0xd807aa98a3030242ull,
0x12835b0145706fbeull,
0x243185be4ee4b28cull,
0x550c7dc3d5ffb4e2ull,
0x72be5d74f27b896full,
0x80deb1fe3b1696b1ull,
0x9bdc06a725c71235ull,
0xc19bf174cf692694ull,
0xe49b69c19ef14ad2ull,
0xefbe4786384f25e3ull,
0x0fc19dc68b8cd5b5ull,
0x240ca1cc77ac9c65ull,
0x2de92c6f592b0275ull,
0x4a7484aa6ea6e483ull,
0x5cb0a9dcbd41fbd4ull,
0x76f988da831153b5ull,
0x983e5152ee66dfabull,
0xa831c66d2db43210ull,
0xb00327c898fb213full,
0xbf597fc7beef0ee4ull,
0xc6e00bf33da88fc2ull,
0xd5a79147930aa725ull,
0x06ca6351e003826full,
0x142929670a0e6e70ull,
0x27b70a8546d22ffcull,
0x2e1b21385c26c926ull,
0x4d2c6dfc5ac42aedull,
0x53380d139d95b3dfull,
0x650a73548baf63deull,
0x766a0abb3c77b2a8ull,
0x81c2c92e47edaee6ull,
0x92722c851482353bull,
0xa2bfe8a14cf10364ull,
0xa81a664bbc423001ull,
0xc24b8b70d0f89791ull,
0xc76c51a30654be30ull,
0xd192e819d6ef5218ull,
0xd69906245565a910ull,
0xf40e35855771202aull,
0x106aa07032bbd1b8ull,
0x19a4c116b8d2d0c8ull,
0x1e376c085141ab53ull,
0x2748774cdf8eeb99ull,
0x34b0bcb5e19b48a8ull,
0x391c0cb3c5c95a63ull,
0x4ed8aa4ae3418acbull,
0x5b9cca4f7763e373ull,
0x682e6ff3d6b2b8a3ull,
0x748f82ee5defb2fcull,
0x78a5636f43172f60ull,
0x84c87814a1f0ab72ull,
0x8cc702081a6439ecull,
0x90befffa23631e28ull,
0xa4506cebde82bde9ull,
0xbef9a3f7b2c67915ull,
0xc67178f2e372532bull,
0xca273eceea26619cull,
0xd186b8c721c0c207ull,
0xeada7dd6cde0eb1eull,
0xf57d4f7fee6ed178ull,
0x06f067aa72176fbaull,
0x0a637dc5a2c898a6ull,
0x113f9804bef90daeull,
0x1b710b35131c471bull,
0x28db77f523047d84ull,
0x32caab7b40c72493ull,
0x3c9ebe0a15c9bebcull,
0x431d67c49c100d4cull,
0x4cc5d4becb3e42b6ull,
0x597f299cfc657e2aull,
0x5fcb6fab3ad6faecull,
0x6c44198c4a475817ull};
template<class U>
inline U be_load(const unsigned char* p) {
    U n = 0;
    for (std::size_t i=0;i<sizeof(U);++i) n = (n << 8) | p[i];
    return n;
}
template<class U>
inline void append_be(std::string& s,U n) {
    for(std::size_t i=sizeof(U);i>0;--i) s+=static_cast<char>((n>>((i-1)*8))&255);
}
inline std::vector<unsigned char> digest_pad(std::string_view input,std::size_t block,bool little=false) {
    check_size(input.size());
    std::vector<unsigned char> bytes(input.begin(),input.end());
    bytes.push_back(128);
    auto tail=block==128?16u:8u;
    while((bytes.size()+tail)%block) bytes.push_back(0);
    if(block==128) bytes.insert(bytes.end(),8,0);
    auto n=std::uint64_t(input.size())*8;
    for(unsigned i=0;i<8;++i) bytes.push_back(static_cast<unsigned char>(n >> (8*(little?i:7-i))));
    return bytes;
}
inline std::string sha1(std::string_view input) {
    auto bytes=digest_pad(input,64);
    std::array<std::uint32_t,5> h{0x67452301u,0xefcdab89u,0x98badcfeu,0x10325476u,0xc3d2e1f0u};
    for(std::size_t off=0;off<bytes.size();off+=64) {
        std::array<std::uint32_t,80> w{};
        for(int i=0;i<16;++i) w[i]=be_load<std::uint32_t>(&bytes[off+4*i]);
        for(int i=16;i<80;++i) w[i]=std::rotl(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
        auto [a,b,c,d,e]=h;
        for(int i=0;i<80;++i) {
            std::uint32_t f,k;
            if(i<20){f=(b&c)|(~b&d);k=0x5a827999u;}
            else if(i<40){f=b^c^d;k=0x6ed9eba1u;}
            else if(i<60){f=(b&c)|(b&d)|(c&d);k=0x8f1bbcdcu;}
            else{f=b^c^d;k=0xca62c1d6u;}
            auto t=std::rotl(a,5)+f+e+k+w[i];
            e=d; d=c; c=std::rotl(b,30); b=a; a=t;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;
    }
    std::string result;for(auto n:h) append_be(result,n);return result;
}
template<class U, std::size_t Rounds>
inline std::string sha2(std::string_view input,std::array<U,8> h,const std::array<U,Rounds>& constants,
                       std::size_t words=8) {
    constexpr bool wide=sizeof(U)==8;
    constexpr auto block=sizeof(U)*16;
    auto bytes=digest_pad(input,block);
    auto low0=[](U x){if constexpr(wide) return std::rotr(x,1)^std::rotr(x,8)^(x>>7);else return std::rotr(x,7)^std::rotr(x,18)^(x>>3);};
    auto low1=[](U x){if constexpr(wide) return std::rotr(x,19)^std::rotr(x,61)^(x>>6);else return std::rotr(x,17)^std::rotr(x,19)^(x>>10);};
    auto high0=[](U x){if constexpr(wide) return std::rotr(x,28)^std::rotr(x,34)^std::rotr(x,39);else return std::rotr(x,2)^std::rotr(x,13)^std::rotr(x,22);};
    auto high1=[](U x){if constexpr(wide) return std::rotr(x,14)^std::rotr(x,18)^std::rotr(x,41);else return std::rotr(x,6)^std::rotr(x,11)^std::rotr(x,25);};
    for(std::size_t off=0;off<bytes.size();off+=block) {
        std::array<U,Rounds> w{};
        for(std::size_t i=0;i<16;++i) w[i]=be_load<U>(&bytes[off+sizeof(U)*i]);
        for(std::size_t i=16;i<Rounds;++i) w[i]=low1(w[i-2])+w[i-7]+low0(w[i-15])+w[i-16];
        auto [a,b,c,d,e,f,g,j]=h;
        for(std::size_t i=0;i<Rounds;++i) {
            U t1=j+high1(e)+((e&f)^(~e&g))+constants[i]+w[i];
            U t2=high0(a)+((a&b)^(a&c)^(b&c));
            j=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=j;
    }
    std::string result;for(std::size_t i=0;i<words;++i) append_be(result,h[i]);return result;
}
inline std::string sha256(std::string_view input) {
    return sha2<std::uint32_t>(input,{0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u},sha256_k);
}
inline std::string sha512(std::string_view input) {
    return sha2<std::uint64_t>(input,{0x6a09e667f3bcc908ull,0xbb67ae8584caa73bull,0x3c6ef372fe94f82bull,0xa54ff53a5f1d36f1ull,0x510e527fade682d1ull,0x9b05688c2b3e6c1full,0x1f83d9abfb41bd6bull,0x5be0cd19137e2179ull},sha512_k);
}
inline std::string sha384(std::string_view input) {
    return sha2<std::uint64_t>(input,{0xcbbb9d5dc1059ed8ull,0x629a292a367cd507ull,0x9159015a3070dd17ull,0x152fecd8f70e5939ull,0x67332667ffc00b31ull,0x8eb44a8768581511ull,0xdb0c2e0d64f98fa7ull,0x47b5481dbefa4fa4ull},sha512_k,6);
}
inline std::string md5(std::string_view input) {
    constexpr std::array<std::uint32_t,64> k={
        0xd76aa478u,0xe8c7b756u,0x242070dbu,0xc1bdceeeu,0xf57c0fafu,0x4787c62au,0xa8304613u,0xfd469501u,
        0x698098d8u,0x8b44f7afu,0xffff5bb1u,0x895cd7beu,0x6b901122u,0xfd987193u,0xa679438eu,0x49b40821u,
        0xf61e2562u,0xc040b340u,0x265e5a51u,0xe9b6c7aau,0xd62f105du,0x02441453u,0xd8a1e681u,0xe7d3fbc8u,
        0x21e1cde6u,0xc33707d6u,0xf4d50d87u,0x455a14edu,0xa9e3e905u,0xfcefa3f8u,0x676f02d9u,0x8d2a4c8au,
        0xfffa3942u,0x8771f681u,0x6d9d6122u,0xfde5380cu,0xa4beea44u,0x4bdecfa9u,0xf6bb4b60u,0xbebfbc70u,
        0x289b7ec6u,0xeaa127fau,0xd4ef3085u,0x04881d05u,0xd9d4d039u,0xe6db99e5u,0x1fa27cf8u,0xc4ac5665u,
        0xf4292244u,0x432aff97u,0xab9423a7u,0xfc93a039u,0x655b59c3u,0x8f0ccc92u,0xffeff47du,0x85845dd1u,
        0x6fa87e4fu,0xfe2ce6e0u,0xa3014314u,0x4e0811a1u,0xf7537e82u,0xbd3af235u,0x2ad7d2bbu,0xeb86d391u};
    constexpr std::array<int,16> shifts={7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
    auto bytes=digest_pad(input,64,true);
    std::array<std::uint32_t,4> h={0x67452301u,0xefcdab89u,0x98badcfeu,0x10325476u};
    for(std::size_t off=0;off<bytes.size();off+=64) {
        std::array<std::uint32_t,16> w{};
        for(std::size_t i=0;i<16;++i) {
            for(unsigned j=0;j<4;++j) w[i]|=std::uint32_t(bytes[off+4*i+j])<<(8*j);
        }
        auto [a,b,c,d]=h;
        for(unsigned i=0;i<64;++i) {
            std::uint32_t f; unsigned g;
            if(i<16){f=(b&c)|(~b&d);g=i;}
            else if(i<32){f=(d&b)|(~d&c);g=(5*i+1)%16;}
            else if(i<48){f=b^c^d;g=(3*i+5)%16;}
            else{f=c^(b|~d);g=(7*i)%16;}
            auto t=d;d=c;c=b;b+=std::rotl(a+f+k[i]+w[g],shifts[(i/16)*4+i%4]);a=t;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;
    }
    std::string result;
    for(auto n:h) for(unsigned i=0;i<4;++i) result+=char((n>>(8*i))&255);
    return result;
}
inline std::string digest(std::string_view algorithm,std::string_view input) {
    if(algorithm=="MD5") return md5(input);
    if(algorithm=="SHA1") return sha1(input);
    if(algorithm=="SHA256") return sha256(input);
    if(algorithm=="SHA384") return sha384(input);
    if(algorithm=="SHA512") return sha512(input);
    throw std::invalid_argument("unsupported Digest algorithm");
}
}
