#pragma once
#include "abi_internal.hpp"
#include <archlld/link.hpp>
namespace archlld::detail {
LinkOptions options(const archlld_options*);
std::vector<Input> inputs(const archlld_input*,size_t);
void build(archlld_context&,const std::vector<Input>&,const LinkOptions&,bool,archlld_result&);
bool verify_claims(const archbfo::Bytes&,std::string_view);
}
