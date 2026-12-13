/// @file OpenAIpp/Transport.hpp
/// @brief Transport-independent HTTP request, response and body types.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/Cancellation.hpp>
#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/Json.hpp>
#include <OpenAIpp/Url.hpp>

namespace openapipp::http
{
/// @brief HTTP methods used by the OpenAI API.
enum class HttpMethod
{
  get,
  post,
  put,
  patch,
  del,
  head,
  options
};

/// @brief Canonical upper-case spelling of a method.
inline std::string_view
to_string (HttpMethod method)
{
  switch (method)
    {
    case HttpMethod::get:
      return "GET";
    case HttpMethod::post:
      return "POST";
    case HttpMethod::put:
      return "PUT";
    case HttpMethod::patch:
      return "PATCH";
    case HttpMethod::del:
      return "DELETE";
    case HttpMethod::head:
      return "HEAD";
    case HttpMethod::options:
      return "OPTIONS";
    }
  return "GET";
}

/// @brief Parse a method name (case-insensitive).
inline std::optional<HttpMethod>
method_from_string (std::string_view name)
{
  if (name == "GET" || name == "get")
    return HttpMethod::get;
  if (name == "POST" || name == "post")
    return HttpMethod::post;
  if (name == "PUT" || name == "put")
    return HttpMethod::put;
  if (name == "PATCH" || name == "patch")
    return HttpMethod::patch;
  if (name == "DELETE" || name == "delete")
    return HttpMethod::del;
  if (name == "HEAD" || name == "head")
    return HttpMethod::head;
  if (name == "OPTIONS" || name == "options")
    return HttpMethod::options;
  return std::nullopt;
}

/// @brief A single header; order is preserved when sending.
struct Header
{
  std::string name;
  std::string value;
};

using Headers = std::vector<Header>;

namespace detail
{
inline char
lower (char c) noexcept
{
  return (c >= 'A' && c <= 'Z') ? static_cast<char> (c - 'A' + 'a') : c;
}

inline bool
equals_ci (std::string_view lhs, std::string_view rhs) noexcept
{
  if (lhs.size () != rhs.size ())
    return false;
  for (std::size_t i = 0; i < lhs.size (); ++i)
    if (lower (lhs[i]) != lower (rhs[i]))
      return false;
  return true;
}
} // namespace detail

/// @brief Case-insensitive header lookup; returns an empty view when absent.
inline std::string_view
header_value (const Headers &headers, std::string_view name)
{
  for (const auto &header : headers)
    if (detail::equals_ci (header.name, name))
      return header.value;
  return {};
}

/// @brief A non-file multipart field.
struct FormField
{
  std::string name;
  std::string value;
};

/// @brief A file part in a multipart request.
struct FilePart
{
  std::string name;
  std::string filename;
  std::string content;
  std::string content_type = "application/octet-stream";
};

/// @brief A multipart/form-data request body.
struct MultipartForm
{
  std::vector<FormField> fields;
  std::vector<FilePart> files;
};

/// @brief A raw binary body with an explicit media type.
struct BinaryBody
{
  std::string data;
  std::string content_type = "application/octet-stream";
};

/// @brief A request body: none, text, JSON, multipart or binary.
struct Body
{
  std::variant<std::monostate, std::string, core::json, MultipartForm,
               BinaryBody>
      value;
  std::string content_type;

  static Body
  none ()
  {
    return {};
  }

  static Body
  text (std::string text, std::string type = "text/plain; charset=utf-8")
  {
    Body body;
    body.value = std::move (text);
    body.content_type = std::move (type);
    return body;
  }

  static Body
  json_body (core::json json, std::string type = "application/json")
  {
    Body body;
    body.value = std::move (json);
    body.content_type = std::move (type);
    return body;
  }

  static Body
  multipart (MultipartForm form)
  {
    Body body;
    body.value = std::move (form);
    body.content_type = "multipart/form-data";
    return body;
  }

  static Body
  binary (std::string data, std::string type)
  {
    Body body;
    body.value = std::move (data);
    body.content_type = std::move (type);
    return body;
  }

  [[nodiscard]] bool
  empty () const
  {
    return std::holds_alternative<std::monostate> (value);
  }

  [[nodiscard]] const core::json *
  as_json () const
  {
    return std::get_if<core::json> (&value);
  }
};

/// @brief A transport-level request. Paths are relative to the base URL.
struct HttpRequest
{
  HttpMethod method = HttpMethod::get;
  std::string path;
  core::QueryParams query;
  Headers headers;
  Body body;
  std::optional<int> timeout_seconds;
};

/// @brief A transport-level response, including error responses.
struct HttpResponse
{
  int status = 0;
  Headers headers;
  std::string body;
  std::string request_id;
  std::string effective_url;

  [[nodiscard]] bool
  ok () const
  {
    return status >= 200 && status < 300;
  }

  [[nodiscard]] std::string_view
  header (std::string_view name) const
  {
    return header_value (headers, name);
  }

  [[nodiscard]] core::json
  json () const
  {
    return core::json_parse (body);
  }
};

/// @brief Abstract transport; injectable for deterministic tests.
class Transport
{
public:
  virtual ~Transport () = default;

  virtual HttpResponse send (const HttpRequest &request,
                             const core::CancellationToken &token)
      = 0;

  /// @brief Send a request and forward raw response bytes incrementally.
  ///
  /// The default implementation buffers the whole response and invokes
  /// @p on_data once for a successful response. Error bodies are returned
  /// to the caller. Returning false from @p on_data aborts the transfer.
  virtual HttpResponse
  send_stream (const HttpRequest &request,
               const std::function<bool (std::string_view)> &on_data,
               const core::CancellationToken &token)
  {
    auto response = send (request, token);
    token.throw_if_cancelled ();
    if (response.ok () && on_data && !response.body.empty ())
      on_data (response.body);
    return response;
  }
};
} // namespace openapipp::http
