/// @file OpenAIpp/DSL/Spec.hpp
/// @brief Pure, immutable request specifications for the OpenAIpp DSL.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include <MetaTk/DSLtk/DSLtk.hpp>

#include <OpenAIpp/High/High.hpp>

namespace openapipp::dsl
{
namespace dtk = ::dsl;

/// @brief A response request plus DSL-only bookkeeping.
struct RequestSpec
{
  high::ResponseRequest request;
  core::json extra = core::json::object ();
  std::vector<std::string> warnings;

  /// @brief Merge DSL extra fields into a copy of the API request.
  [[nodiscard]] high::ResponseRequest
  merged_request () const
  {
    high::ResponseRequest merged = request;
    for (const auto &item : extra.items ())
      merged.extra[item.key ()] = item.value ();
    return merged;
  }
};

/// @brief Start an empty request specification.
inline RequestSpec
request ()
{
  return RequestSpec{};
}
} // namespace openapipp::dsl
