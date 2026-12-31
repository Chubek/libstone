#pragma once
#include <cstdint>
#include <string>
#include <string_view>
namespace archlld {
struct RelocationClaim {
    std::uint64_t symbol=0,place=0;
    std::int64_t addend=0;
    unsigned bits=64;
    bool pc_relative=false,is_signed=false;
    std::uint64_t encoded=0;
};
// Claims concern ordinary integer S+A or S+A-P and exact field bits only.
std::string prove_relocation(const RelocationClaim&);
bool verify_relocation(const RelocationClaim&,std::string_view);
struct LayoutClaim {
    std::uint64_t start=0,size=0,end=0,alignment=1,prior_end=0;
};
std::string prove_layout(const LayoutClaim&);
bool verify_layout(const LayoutClaim&,std::string_view);
}
