#include <shiba30/interop.hpp>
#include <filesystem>
#include <iostream>
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    namespace si=shiba30::interop;
    using K=si::value_kind;
    si::registry r;
    r.trust_module({"foreign","Rust",std::filesystem::absolute(argv[1]),true,
        {{"fixture_add",si::export_kind::scalar,{K::i32,{K::i32,K::i32}}}}});
    auto add=r.bind("foreign","fixture_add");
    auto result=std::get<int32_t>(add.invoke({int32_t(20),int32_t(22)}));
    std::cout<<result<<'\n';
    return result==42?0:1;
}
