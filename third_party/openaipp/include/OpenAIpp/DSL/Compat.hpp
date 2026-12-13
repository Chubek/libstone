/// @file OpenAIpp/DSL/Compat.hpp
/// @brief 0.1-compatible DSL entry type and pipe stages.
#pragma once

#include <string>
#include <utility>

#include <OpenAIpp/DSL/Pipeline.hpp>

namespace openapipp::dsl
{
/// @brief Base DSL type retained for 0.1 source compatibility.
struct OpenAI : dtk::DSL<OpenAI, dtk::Pipeline>
{
};

inline constexpr auto
models_list ()
{
  return dtk::pipe (
      [] (openapipp::high::Client &client) {
        return client.models_list_json ();
      });
}

inline constexpr auto
responses_create (std::string body_json)
{
  return dtk::pipe ([body = std::move (body_json)] (
                        openapipp::high::Client &client) {
    return client.responses_create_json (body).json;
  });
}
} // namespace openapipp::dsl
