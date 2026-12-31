#pragma once
#include "abi_internal.hpp"
#include <archlld/link.hpp>
#include <archlld/embedding.h>
namespace archlld::detail {
LinkOptions options(const archlld_options*);
LinkOptions extended_options(const archlld_link_config*);
bool extended_proof(const archlld_link_config*);
std::vector<Input> inputs(const archlld_input*,size_t);
void build(archlld_context&,const std::vector<Input>&,const LinkOptions&,bool,archlld_result&);
bool verify_claims(const archbfo::Bytes&,std::string_view);
}
