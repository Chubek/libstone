#pragma once
#include <cstdlib>
#include <iostream>
#include <vector>
namespace simdette_test {
using test_fn=void(*)();
struct entry {const char* name;test_fn run;};
inline std::vector<entry>& tests(){static std::vector<entry> out;return out;}
struct registrar {registrar(const char* name,test_fn f){tests().push_back({name,f});}};
inline int run(){
    for(auto const& t:tests()){t.run();std::cout<<"PASS "<<t.name<<"\n";}
    return 0;
}
}
#define SIMD_TEST(NAME) static void NAME(); static simdette_test::registrar reg_##NAME(#NAME,&NAME); static void NAME()
#define SIMD_EXPECT(...) do {if(!(__VA_ARGS__)){std::cerr<<__FILE__<<":"<<__LINE__<<": " #__VA_ARGS__ "\n";std::abort();}}while(false)
