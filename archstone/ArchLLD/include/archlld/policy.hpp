#pragma once
#include <archlld/link.hpp>
#include <archlld/extensions.hpp>
namespace archlld {
// Facts for trusted extension providers; immutable input/output snapshots.
ext::Facts analysis_facts(const LinkResult&,const LinkOptions&);
LinkResult apply_policy(const archbfo::Registry&,const std::vector<Input>&,LinkOptions,const ext::ScriptPolicy&);
ext::ScriptPolicy rewrite_policy(const LinkResult&,std::string_view rules);
LinkResult script_link(const archbfo::Registry&,const std::vector<Input>&,LinkOptions,std::string_view language,std::string_view source);
LinkResult unix_link(const archbfo::Registry&,const std::vector<Input>&,LinkOptions,const ext::LdScript&);
// Candidate comparison is deterministic and does not mutate any session.
// Cost is exact output size, then mapped size, then the candidate's index.
struct Speculation {size_t selected;LinkResult result;std::vector<std::string> diagnostics;};
Speculation speculate(const archbfo::Registry&,const std::vector<Input>&,const std::vector<LinkOptions>&);
}
