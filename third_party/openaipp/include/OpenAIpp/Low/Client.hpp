/// @file OpenAIpp/Low/Client.hpp
/// @brief Legacy-compatible HTTP client used by the raw endpoint bindings.
#pragma once

#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <OpenAIpp/Config.hpp>
#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/HttpClient.hpp>
#include <OpenAIpp/Transport.hpp>

namespace openapipp::low
{
using core::ClientConfig;
using core::from_env;

/// @brief 0.1-compatible HTTP exception with structured information.
class HttpError : public core::ApiError
{
public:
  HttpError (std::string message, int status = 0, std::string body = {},
             int transport_error = 0)
      : core::ApiError (message, status, body), http_status (status),
        transport_error (transport_error), response_body (std::move (body))
  {
  }

  HttpError (std::string message, int status, std::string body,
             int transport_error, std::string request_id)
      : core::ApiError (message, status, body, std::move (request_id)),
        http_status (status), transport_error (transport_error),
        response_body (std::move (body))
  {
  }

  int http_status = 0;
  int transport_error = 0;
  std::string response_body;
};

/// @brief Raw HTTP client used by all low-level endpoint functions.
class HttpClient
{
public:
  explicit HttpClient (core::ClientConfig cfg,
                       std::shared_ptr<http::Transport> transport = {})
      : http_ (std::move (cfg), std::move (transport))
  {
  }

  [[nodiscard]] const core::ClientConfig &
  config () const noexcept
  {
    return http_.config ();
  }

  [[nodiscard]] http::Client &
  http () noexcept
  {
    return http_;
  }

  [[nodiscard]] const http::Client &
  http () const noexcept
  {
    return http_;
  }

  http::HttpResponse
  request (http::HttpMethod method, std::string_view path,
           http::Body body = http::Body::none (),
           core::QueryParams query = {}, http::Headers headers = {},
           const core::CancellationToken &token = {})
  {
    return http_.request (method, std::string (path), std::move (body),
                          std::move (query), std::move (headers), token);
  }

  http::HttpResponse
  request (const http::HttpRequest &request,
           const core::CancellationToken &token = {})
  {
    return http_.request (request, token);
  }

  std::string
  get (std::string_view path, core::QueryParams query = {})
  {
    return translate ([&] {
      return http_.request_text (http::HttpMethod::get, std::string (path),
                                 http::Body::none (), std::move (query));
    });
  }

  std::string
  del (std::string_view path, core::QueryParams query = {})
  {
    return translate ([&] {
      return http_.request_text (http::HttpMethod::del, std::string (path),
                                 http::Body::none (), std::move (query));
    });
  }

  std::string
  post (std::string_view path, std::string body)
  {
    return post (path, std::move (body), {});
  }

  std::string
  post (std::string_view path, std::string body, core::QueryParams query)
  {
    return translate ([&] {
      return http_.request_text (
          http::HttpMethod::post, std::string (path),
          http::Body::text (std::move (body), "application/json"),
          std::move (query));
    });
  }

  std::string
  patch (std::string_view path, std::string body)
  {
    return translate ([&] {
      return http_.request_text (
          http::HttpMethod::patch, std::string (path),
          http::Body::text (std::move (body), "application/json"));
    });
  }

  std::string
  post_multipart (std::string_view path, http::MultipartForm form)
  {
    return translate ([&] {
      return http_.request_text (http::HttpMethod::post, std::string (path),
                                 http::Body::multipart (std::move (form)));
    });
  }

  std::string
  get_bytes (std::string_view path, core::QueryParams query = {})
  {
    http::Headers headers{ { "Accept", "application/octet-stream" } };
    return translate ([&] {
      return http_.request_text (http::HttpMethod::get, std::string (path),
                                 http::Body::none (), std::move (query),
                                 std::move (headers));
    });
  }

private:
  template <class Function>
  static auto
  translate (Function &&function) -> decltype (function ())
  {
    try
      {
        return function ();
      }
    catch (const core::ApiError &error)
      {
        throw HttpError (error.what (), error.status (), error.body (), 0,
                         error.request_id ());
      }
    catch (const core::TransportError &error)
      {
        throw HttpError (error.what (), 0, {}, error.transport_code ());
      }
  }

  http::Client http_;
};

/// @brief Fill `{name}` placeholders with percent-encoded path segments.
inline std::string
fill_path (std::string_view pattern,
           std::initializer_list<std::pair<std::string_view, std::string_view>>
               values)
{
  std::string out;
  out.reserve (pattern.size () + 16);
  for (std::size_t i = 0; i < pattern.size ();)
    {
      if (pattern[i] != '{')
        {
          out.push_back (pattern[i++]);
          continue;
        }
      const auto end = pattern.find ('}', i + 1);
      if (end == std::string_view::npos)
        throw std::invalid_argument ("unterminated path placeholder");
      const auto name = pattern.substr (i + 1, end - i - 1);
      bool found = false;
      for (const auto &[key, value] : values)
        if (key == name)
          {
            out += core::url_encode_path_segment (value);
            found = true;
            break;
          }
      if (!found)
        throw std::invalid_argument ("missing path parameter: "
                                     + std::string (name));
      i = end + 1;
    }
  return out;
}
} // namespace openapipp::low
