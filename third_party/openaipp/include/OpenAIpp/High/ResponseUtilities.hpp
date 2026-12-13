/// @file OpenAIpp/High/ResponseUtilities.hpp
/// @brief Typed input-token counting and context compaction helpers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/High/Responses.hpp>
#include <OpenAIpp/Low/Responses.hpp>

namespace openapipp::high
{
/// @brief An input-token count request. Every field may be omitted.
struct ResponseInputTokensRequest
{
  std::optional<std::string> model;
  std::optional<ResponseInput> input;
  std::optional<std::string> previous_response_id;
  std::optional<std::string> instructions;
  std::optional<std::vector<Tool>> tools;
  std::optional<ToolChoice> tool_choice;
  std::optional<bool> parallel_tool_calls;
  std::optional<core::json> text;
  std::optional<core::json> reasoning;
  std::optional<std::string> truncation;
  std::optional<std::string> personality;
  std::optional<core::json> conversation;
  std::optional<core::json> access_programs;

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = core::json::object ();
    if (model)
      body["model"] = *model;
    if (input)
      high::to_json (body["input"], *input);
    if (previous_response_id)
      body["previous_response_id"] = *previous_response_id;
    if (instructions)
      body["instructions"] = *instructions;
    if (tools)
      {
        body["tools"] = core::json::array ();
        for (const auto &tool : *tools)
          {
            core::json encoded;
            high::to_json (encoded, tool);
            body["tools"].push_back (std::move (encoded));
          }
      }
    if (tool_choice)
      high::to_json (body["tool_choice"], *tool_choice);
    if (parallel_tool_calls)
      body["parallel_tool_calls"] = *parallel_tool_calls;
    if (text)
      body["text"] = *text;
    if (reasoning)
      body["reasoning"] = *reasoning;
    if (truncation)
      body["truncation"] = *truncation;
    if (personality)
      body["personality"] = *personality;
    if (conversation)
      body["conversation"] = *conversation;
    if (access_programs)
      body["access_programs"] = *access_programs;
    return body;
  }
};

/// @brief Compact existing context or the items supplied in input.
struct ResponseCompactionRequest
{
  std::string model;
  std::optional<ResponseInput> input;
  std::optional<std::string> previous_response_id;
  std::optional<std::string> instructions;
  /// Unset omits the field; assigning nullptr sends JSON null.
  std::optional<std::variant<std::nullptr_t, std::string>> safety_identifier;
  std::optional<core::json> image;
  std::optional<std::string> prompt_cache_key;
  std::optional<std::string> prompt_cache_retention;
  std::optional<core::json> prompt_cache_options;
  std::optional<std::string> service_tier;

  [[nodiscard]] core::json
  to_json () const
  {
    if (model.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "response compaction requires a model");
    core::json body = { { "model", model } };
    if (input)
      high::to_json (body["input"], *input);
    if (previous_response_id)
      body["previous_response_id"] = *previous_response_id;
    if (instructions)
      body["instructions"] = *instructions;
    if (safety_identifier)
      std::visit ([&] (const auto &id) { body["safety_identifier"] = id; },
                  *safety_identifier);
    if (image)
      body["image"] = *image;
    if (prompt_cache_key)
      body["prompt_cache_key"] = *prompt_cache_key;
    if (prompt_cache_retention)
      body["prompt_cache_retention"] = *prompt_cache_retention;
    if (prompt_cache_options)
      body["prompt_cache_options"] = *prompt_cache_options;
    if (service_tier)
      body["service_tier"] = *service_tier;
    return body;
  }
};

struct ResponseCompaction
{
  core::ResponseId id;
  std::string object;
  std::int64_t created_at = 0;
  std::optional<std::string> safety_identifier;
  std::optional<core::json> image;
  std::optional<std::string> service_tier;
  Usage usage;
  /// Every item is a RawItem, so output can be reused as ResponseInput.
  std::vector<InputItem> output;
  core::json raw;

  static ResponseCompaction
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ResponseCompaction result;
      result.id = core::ResponseId (source.at ("id").get<std::string> ());
      result.object = source.value ("object", "response.compaction");
      result.created_at = source.at ("created_at").get<std::int64_t> ();
      const auto &safety_id = source.at ("safety_identifier");
      if (!safety_id.is_null ())
        result.safety_identifier = safety_id.get<std::string> ();
      if (source.contains ("image"))
        result.image = source.at ("image");
      if (source.contains ("service_tier"))
        result.service_tier = source.at ("service_tier").get<std::string> ();
      result.usage = Usage::from_json (source.at ("usage"));
      const auto &items = source.at ("output");
      if (!items.is_array ())
        throw core::JsonError ("response compaction output must be an array");
      result.output.reserve (items.size ());
      for (const auto &item : items)
        result.output.emplace_back (RawItem{ item });
      result.raw = source;
      return result;
    });
  }
};

/// @brief Count the tokens represented by the request's input and context.
inline std::int64_t
responses_input_tokens (low::HttpClient &client,
                        const ResponseInputTokensRequest &request = {})
{
  const auto source = core::json_parse (low::responses_input_tokens (
      client, core::json_dump (request.to_json ())));
  return detail::decode ([&] {
    const auto &count = source.at ("input_tokens");
    if (!count.is_number_integer ()
        || (count.is_number_unsigned ()
            && count.get<std::uint64_t> ()
                   > std::numeric_limits<std::int64_t>::max ()))
      throw core::JsonError ("input_tokens must be a 64-bit integer");
    return count.get<std::int64_t> ();
  });
}

/// @brief Compact context and return the resulting reusable items.
inline ResponseCompaction
responses_compact (low::HttpClient &client,
                    const ResponseCompactionRequest &request)
{
  return ResponseCompaction::from_json (core::json_parse (
      low::responses_compact (client, core::json_dump (request.to_json ()))));
}
} // namespace openapipp::high
