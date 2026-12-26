#pragma once
#include "ProofTerm.hpp"
#include "Theory.hpp"
namespace Firestone::proof {
inline constexpr unsigned certificate_version=1;
struct Certificate {
    unsigned version=certificate_version;
    std::string theory_identity;
    std::vector<ProofNode> nodes;
    ProofId root;
    Judgment claim;
};
inline Certificate certificate(const Theory& theory, std::vector<ProofNode> nodes, ProofId root, Judgment claim,Limits limits={}){
    return {certificate_version,theory.identity(limits),std::move(nodes),root,std::move(claim)};
}
}
