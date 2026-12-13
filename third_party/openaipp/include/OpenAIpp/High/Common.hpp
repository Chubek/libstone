/// @file OpenAIpp/High/Common.hpp
/// @brief Shared high-level decode helpers, errors and pagination.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/Json.hpp>
#include <OpenAIpp/Types.hpp>
#include <OpenAIpp/Url.hpp>

namespace openapipp::high
{
using core::DeletedObject;
using core::Metadata;
using core::Page;
using core::Usage;

/// @brief Error object returned inside response payloads.
struct ResponseError
{
  std::string code;
  std::string message;
  core::json raw;

  static ResponseError
  from_json (const core::json &source)
  {
    ResponseError out;
    out.code = source.value ("code", "");
    out.message = source.value ("message", "");
    out.raw = source;
    return out;
  }
};

inline void
to_json (core::json &target, const ResponseError &error)
{
  target = { { "code", error.code }, { "message", error.message } };
}

inline void
from_json (const core::json &source, ResponseError &error)
{
  error = ResponseError::from_json (source);
}

namespace detail
{
/// @brief Run a decoder, converting third-party exceptions to JsonError.
template <class Function>
auto
decode (Function &&function) -> decltype (function ())
{
  try
    {
      return function ();
    }
  catch (const core::JsonError &)
    {
      throw;
    }
  catch (const std::exception &error)
    {
      throw core::JsonError (std::string ("failed to decode payload: ")
                             + error.what ());
    }
}

/// @brief Decode a value with a static T::from_json.
template <class T>
T
parse (const core::json &source)
{
  return decode ([&] { return T::from_json (source); });
}

inline std::string
optional_string (const core::json &source, const char *key)
{
  const auto it = source.find (key);
  if (it == source.end () || it->is_null ())
    return {};
  return it->get<std::string> ();
}
} // namespace detail

/// @brief Cursor parameters accepted by paginated list endpoints.
struct PageRequest
{
  std::optional<std::string> after;
  std::optional<std::string> before;
  std::optional<int> limit;
  std::optional<std::string> order;

  [[nodiscard]] core::QueryParams
  to_query () const
  {
    core::QueryParams query;
    if (after)
      query.push_back ({ "after", *after });
    if (before)
      query.push_back ({ "before", *before });
    if (limit)
      query.push_back ({ "limit", std::to_string (*limit) });
    if (order)
      query.push_back ({ "order", *order });
    return query;
  }
};

/// @brief Follow a cursor paginated fetch function up to a bounded limit.
///
/// Fetch has the signature `Page<T>(const PageRequest&)`.
template <class Fetch>
auto
collect_pages (Fetch &&fetch, int page_limit = 100, int max_pages = 100)
{
  if (page_limit <= 0 || max_pages <= 0)
    throw core::Error (core::ErrorCode::invalid_argument,
                       "pagination limits must be positive");
  PageRequest request;
  request.limit = page_limit;
  auto first = fetch (request);
  using PageType = std::decay_t<decltype (first)>;
  using T = typename std::decay_t<decltype (first.data)>::value_type;

  std::vector<T> out;
  PageType page = std::move (first);
  for (int page_index = 0; page_index < max_pages; ++page_index)
    {
      for (auto &item : page.data)
        out.push_back (std::move (item));
      if (!page.has_more || !page.last_id || page.last_id->empty ())
        return out;
      if (page.last_id == request.after)
        throw core::Error (core::ErrorCode::internal,
                           "pagination cursor did not advance");
      request.after = page.last_id;
      page = fetch (request);
    }
  throw core::Error (core::ErrorCode::internal,
                     "pagination exceeded max_pages without finishing");
}
} // namespace openapipp::high
