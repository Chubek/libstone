#ifndef XBIND_CODEGEN_COMMON_HPP
#define XBIND_CODEGEN_COMMON_HPP

#include "xbind_qamrpp.hpp"

#include <map>
#include <string_view>

namespace xbind::codegen::detail {
const qamrpp::Target& require_target(const qamrpp::Manifest& manifest, std::string_view name);
std::map<std::string, qamrpp::Typedef> target_types(const qamrpp::Manifest& manifest,
                                                  const qamrpp::Target& selected,
                                                  const std::string& root);
std::string option(const qamrpp::Options& opts, const std::string& key);
void check_direct_link(const qamrpp::Manifest& manifest, const std::string& target);
void check_c_abi(const qamrpp::Manifest& manifest, const qamrpp::Target& target);
} // namespace xbind::codegen::detail

#endif
