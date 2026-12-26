#pragma once
#include "Inference.hpp"
#include "Resolution.hpp"
#include "Arithmetic.hpp"
namespace Firestone::proof {
using ProofId = std::size_t;
struct ProofNode {
    Rule rule;
    std::vector<ProofId> premises;
    std::vector<Term> terms;
    std::string name;
    CNF clauses;
    std::vector<Integer> weights;
    ProofNode(Rule r, std::vector<ProofId> p = {}, std::vector<Term> t = {},
              std::string n = {}, CNF c = {}, std::vector<Integer> w = {})
        : rule(r),premises(std::move(p)),terms(std::move(t)),name(std::move(n)),clauses(std::move(c)),weights(std::move(w)) {}
};
class ProofBuilder {
    std::vector<ProofNode> nodes_;
public:
    ProofId add(ProofNode node){
        for(auto p:node.premises)require(p<nodes_.size(),"forward proof edge");
        bounded(nodes_.size()<structural_limit,"proof builder size limit");
        auto id=nodes_.size();nodes_.push_back(std::move(node));return id;
    }
    const auto& nodes() const noexcept {return nodes_;}
    std::vector<ProofNode> release(){return std::move(nodes_);}
};
}
