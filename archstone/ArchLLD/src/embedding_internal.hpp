#pragma once
#include "loader_abi_internal.hpp"
#include <archlld/embedding.h>
#include <archlld/proof.hpp>
namespace archlld::embed_detail {
struct Export {std::string name,forwarder;uint64_t address=0;uint32_t ordinal=0,flags=0;};
struct LayoutEvidence {LayoutClaim claim;std::string certificate;};
struct TLS {loader::Bytes initial;uint64_t zero_fill=0,alignment=1,index_address=0;std::optional<uint32_t> index;};
}
struct archlld_prepared_image {
    std::string name;
    archlld::loader::Image image;
    bool prepared=false, proof_checked=false;
    std::vector<std::string> fixup_proofs;
    std::vector<archlld::embed_detail::LayoutEvidence> layout_proofs;
    std::vector<archlld::embed_detail::Export> exports;
    std::optional<archlld::embed_detail::TLS> tls;
    std::vector<archlld_lifecycle_view> lifecycle;
};

namespace archlld::embed_detail {
void certify_image(archlld_prepared_image&);
void verify_image(const archlld_prepared_image&);
}
