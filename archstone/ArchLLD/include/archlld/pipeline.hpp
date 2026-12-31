#pragma once
#include <archlld/policy.hpp>
#include <functional>
namespace archlld {
// A compiler owns the IR and semantic correctness of replacement object files.
// ArchLLD validates the replacements using its ordinary link/ABI checks.
struct TransformContext {
    const std::vector<Input>& inputs;
    const LinkResult& preliminary;
    const ext::Facts& facts;
};
using ObjectTransform=std::function<std::vector<Input>(const TransformContext&)>;
class Pipeline {
    ext::Registry registry_;
    std::vector<std::string> filters_,policies_;
    std::vector<ObjectTransform> transforms_;
public:
    ext::Registry& extensions() noexcept{return registry_;}
    void filter(std::string name);
    void policy(std::string name);
    void transform(ObjectTransform);
    LinkResult run(const archbfo::Registry&,std::vector<Input>,LinkOptions={}) const;
};
// Measured hotness is caller-supplied. Profile only names allocated sections;
// ties preserve the UTF-8 byte order and permission groups remain separate.
LinkOptions profile_order(const LinkResult&,LinkOptions,const std::map<std::string,U,std::less<>>& counts);
}
