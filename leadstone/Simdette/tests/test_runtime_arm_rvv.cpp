#include "simdette/simdette.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>
#include <string_view>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif
using namespace simdette;
#define CHECK(...) do{if(!(__VA_ARGS__)){std::cerr<<"FAIL line "<<__LINE__<<": " #__VA_ARGS__ "\n";std::abort();}}while(false)
int main(int argc,char** argv){
    auto f=runtime::features(); auto b=runtime::choose();
    if(argc>1){
        std::string_view expected=argv[1];
        if(expected=="sve")CHECK(b==runtime::backend::sve&&f.sve);
        else if(expected=="neon")CHECK(b==runtime::backend::neon&&f.asimd&&!f.sve);
        else if(expected=="rvv")CHECK(b==runtime::backend::rvv&&f.rvv);
        else if(expected=="no-rvv")CHECK(b!=runtime::backend::rvv&&!f.rvv);
        else CHECK(false);
    }
    std::vector<std::uint8_t> v(1200);for(std::size_t i=0;i<v.size();++i)v[i]=(i%13==12?42:std::uint8_t(i*7));
    for(std::size_t n=0;n<v.size();n+=3){
        std::span<const std::uint8_t> s(v.data(),n);
        auto first=std::find(s.begin(),s.end(),42);auto count=std::count(s.begin(),s.end(),42);
        for(auto backend:{runtime::backend::automatic,runtime::backend::neon,runtime::backend::sve,runtime::backend::rvv,runtime::backend::scalar}){
            CHECK(runtime::find_byte(s,42,backend)==static_cast<std::size_t>(first-s.begin()));
            CHECK(runtime::count_byte(s,42,backend)==static_cast<std::size_t>(count));
        }
    }
    const std::string_view str="123456789";auto bytes=std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(str.data()),str.size());
    CHECK(runtime::crc32c(bytes)==0xe3069283u);
#if defined(__unix__) || defined(__APPLE__)
    std::size_t page=static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    auto mem=static_cast<std::uint8_t*>(mmap(nullptr,page*2,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
    CHECK(mem!=MAP_FAILED&&mprotect(mem+page,page,PROT_NONE)==0);
    mem[page-1]=42;auto tail=std::span<const std::uint8_t>(mem+page-1,1);
    CHECK(runtime::find_byte(tail,42)==0&&runtime::count_byte(tail,42)==1&&runtime::find_byte(tail,0)==1);
    CHECK(munmap(mem,page*2)==0);
#endif
    std::cout<<"Baseline runtime dispatch PASS: backend "<<static_cast<int>(b)<<", asimd="<<f.asimd<<", sve="<<f.sve<<", rvv="<<f.rvv<<"\n";
}
