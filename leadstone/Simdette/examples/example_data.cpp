#include "simdette/simdette.hpp"
#include <iostream>
#include <string_view>
int main() {
    using namespace simdette;
    constexpr std::string_view text="A portable SIMD library, on many systems.";
    std::span<const data::byte> bytes(reinterpret_cast<const data::byte*>(text.data()),text.size());
    aligned_vector<data::byte> output(text.size());
    if(!data::lower(bytes,output))return 1;
    std::cout.write(reinterpret_cast<const char*>(output.data()),output.size());
    std::cout<<"\nSpaces: "<<runtime::count_byte(bytes,' ')<<"\n";
    std::cout<<"CRC32C: "<<std::hex<<runtime::crc32c(bytes)<<"\n";
    using U=batch<std::uint32_t,portable128>;
    auto v=U{2,4,8,16};
    auto m=greater(v,U(5));
    auto packed=compress(v,m);
    std::cout<<std::dec<<"Compact count="<<packed.count<<", first="<<packed.values[0]<<"\n";
}
