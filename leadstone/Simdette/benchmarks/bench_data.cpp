#include "simdette/simdette.hpp"
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <vector>
int main(){
    std::vector<std::uint8_t> v(16*1024*1024);
    std::uint32_t x=1;for(auto& b:v){x=1664525u*x+1013904223u;b=static_cast<std::uint8_t>(x>>24);}
    auto expected=simdette::runtime::count_byte(v,0,simdette::runtime::backend::scalar);
    for(auto b:{simdette::runtime::backend::scalar,simdette::runtime::backend::sse2,simdette::runtime::backend::avx2,simdette::runtime::backend::avx512bw}){
        if(!simdette::runtime::available(b))continue;
        std::size_t sum=0;auto t0=std::chrono::steady_clock::now();
        for(unsigned i=0;i<20;++i)sum+=simdette::runtime::count_byte(v,static_cast<std::uint8_t>(i),b);
        auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
        if(simdette::runtime::count_byte(v,0,b)!=expected)return 1;
        std::cout<<static_cast<int>(b)<<": "<<std::fixed<<std::setprecision(2)<<v.size()*20.0/elapsed/1e9<<" GB/s, count="<<sum<<"\n";
    }
}
