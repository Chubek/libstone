/// @file OpenAIpp/HttpTransport.hpp
/// @brief cpp-httplib implementation of the transport interface.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <random>
#include <sstream>
#include <string>
#include <utility>

#include <httplib.h>

#include <OpenAIpp/Config.hpp>
#include <OpenAIpp/Transport.hpp>

namespace openapipp::http
{
/// @brief Low-level cpp-httplib tuning knobs.
struct TransportOptions
{
  int connect_timeout_seconds = 10;
  int read_timeout_seconds = 60;
  int write_timeout_seconds = 60;
  bool verify_tls = true;
  std::string ca_bundle_path;
  std::string proxy;
};

namespace detail
{
inline bool
retryable_httplib_error (httplib::Error error) noexcept
{
  switch (error)
    {
    case httplib::Error::Connection:
    case httplib::Error::Read:
    case httplib::Error::Write:
    case httplib::Error::ConnectionTimeout:
    case httplib::Error::ProxyConnection:
    case httplib::Error::ConnectionClosed:
    case httplib::Error::Timeout:
    case httplib::Error::ResourceExhaustion:
      return true;
    default:
      return false;
    }
}

inline std::string
make_boundary ()
{
  static std::atomic<std::uint64_t> counter{ 0 };
  std::random_device device;
  std::mt19937_64 generator (device () ^ counter.fetch_add (1));
  std::uniform_int_distribution<std::uint64_t> distribution;
  std::ostringstream out;
  out << "openaipp-" << std::hex << distribution (generator)
      << distribution (generator);
  return out.str ();
}

inline std::string
quote_form_value (std::string_view value)
{
  std::string out;
  out.reserve (value.size ());
  for (char c : value)
    {
      if (c == '"' || c == '\\')
        out.push_back ('\\');
      if (c == '\r' || c == '\n')
        continue;
      out.push_back (c);
    }
  return out;
}

inline std::string
encode_multipart (const MultipartForm &form, const std::string &boundary)
{
  std::string out;
  for (const auto &field : form.fields)
    {
      out += "--";
      out += boundary;
      out += "\r\nContent-Disposition: form-data; name=\"";
      out += quote_form_value (field.name);
      out += "\"\r\n\r\n";
      out += field.value;
      out += "\r\n";
    }
  for (const auto &file : form.files)
    {
      out += "--";
      out += boundary;
      out += "\r\nContent-Disposition: form-data; name=\"";
      out += quote_form_value (file.name);
      out += "\"; filename=\"";
      out += quote_form_value (file.filename);
      out += "\"\r\nContent-Type: ";
      out += file.content_type.empty () ? "application/octet-stream"
                                        : file.content_type;
      out += "\r\n\r\n";
      out += file.content;
      out += "\r\n";
    }
  out += "--";
  out += boundary;
  out += "--\r\n";
  return out;
}

inline Headers
to_headers (const httplib::Headers &headers)
{
  Headers out;
  out.reserve (headers.size ());
  for (const auto &header : headers)
    out.push_back ({ header.first, header.second });
  return out;
}
} // namespace detail

/// @brief Transport backed by cpp-httplib.
///
/// A fresh client is created for every request so instances are safe to use
/// from multiple threads and so per-request timeouts are exact.
class HttplibTransport final : public Transport
{
public:
  explicit HttplibTransport (const core::ClientConfig &config)
      : HttplibTransport (config, options_from (config))
  {
  }

  HttplibTransport (const core::ClientConfig &config, TransportOptions options)
      : config_ (config), base_ (core::parse_base_url (config.base_url)),
        options_ (std::move (options))
  {
    if (options_.read_timeout_seconds <= 0)
      options_.read_timeout_seconds = config_.timeout_seconds;
    if (options_.connect_timeout_seconds <= 0)
      options_.connect_timeout_seconds = config_.connect_timeout_seconds;
    if (options_.write_timeout_seconds <= 0)
      options_.write_timeout_seconds = config_.timeout_seconds;
  }

  [[nodiscard]] const core::ParsedUrl &
  base () const noexcept
  {
    return base_;
  }

  HttpResponse
  send (const HttpRequest &request,
        const core::CancellationToken &token) override
  {
    return perform (request, nullptr, token);
  }

  HttpResponse
  send_stream (
      const HttpRequest &request,
      const std::function<bool (std::string_view)> &on_data,
      const core::CancellationToken &token) override
  {
    return perform (request, on_data, token);
  }

private:
  static TransportOptions
  options_from (const core::ClientConfig &config)
  {
    TransportOptions options;
    options.connect_timeout_seconds = config.connect_timeout_seconds;
    options.read_timeout_seconds = config.timeout_seconds;
    options.write_timeout_seconds = config.timeout_seconds;
    options.verify_tls = config.verify_tls;
    options.ca_bundle_path = config.ca_bundle_path;
    return options;
  }

  std::string
  authority () const
  {
    std::string out = base_.ipv6 ? "[" + base_.host + "]" : base_.host;
    out += ":" + std::to_string (base_.port);
    return out;
  }

  httplib::Client
  make_client (const HttpRequest &request) const
  {
    httplib::Client client (base_.scheme + "://" + authority ());
    const int read_timeout = request.timeout_seconds.value_or (
        options_.read_timeout_seconds);
    const int connect_timeout
        = std::min (options_.connect_timeout_seconds, read_timeout);
    client.set_connection_timeout (connect_timeout, 0);
    client.set_read_timeout (read_timeout, 0);
    client.set_write_timeout (options_.write_timeout_seconds, 0);
    client.set_follow_location (false);
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
    client.enable_server_certificate_verification (options_.verify_tls);
    if (!options_.ca_bundle_path.empty ())
      client.set_ca_cert_path (options_.ca_bundle_path);
#endif
    if (!options_.proxy.empty ())
      {
        const auto colon = options_.proxy.rfind (':');
        if (colon != std::string::npos)
          {
            try
              {
                const int port = std::stoi (options_.proxy.substr (colon + 1));
                client.set_proxy (options_.proxy.substr (0, colon), port);
              }
            catch (...)
              {
              }
          }
      }
    return client;
  }

  HttpResponse
  perform (const HttpRequest &request,
           const std::function<bool (std::string_view)> &on_data,
           const core::CancellationToken &token)
  {
    token.throw_if_cancelled ();

    httplib::Request outbound;
    outbound.method = std::string (to_string (request.method));
    outbound.path = core::append_query (
        core::join_path (base_.base_path, request.path), request.query);

    for (const auto &header : request.headers)
      outbound.headers.emplace (header.name, header.value);

    if (auto text = std::get_if<std::string> (&request.body.value))
      outbound.body = *text;
    else if (auto value = std::get_if<core::json> (&request.body.value))
      outbound.body = core::json_dump (*value);
    else if (auto binary = std::get_if<BinaryBody> (&request.body.value))
      outbound.body = binary->data;
    else if (auto form = std::get_if<MultipartForm> (&request.body.value))
      {
        const std::string boundary = detail::make_boundary ();
        outbound.body = detail::encode_multipart (*form, boundary);
        outbound.headers.erase ("Content-Type");
        outbound.headers.emplace ("Content-Type",
                                  "multipart/form-data; boundary=" + boundary);
      }

    if (!request.body.empty ()
        && !std::holds_alternative<MultipartForm> (request.body.value)
        && outbound.headers.find ("Content-Type") == outbound.headers.end ()
        && !request.body.content_type.empty ())
      outbound.headers.emplace ("Content-Type", request.body.content_type);

    bool aborted = false;
    HttpResponse streamed;
    if (on_data)
      {
        outbound.response_handler = [&] (const httplib::Response &response) {
          streamed.status = response.status;
          streamed.headers = detail::to_headers (response.headers);
          streamed.request_id = request_id (response.headers);
          return !token.cancelled ();
        };
        outbound.content_receiver = [&] (const char *data, std::size_t size,
                                          std::uint64_t, std::uint64_t) {
          if (token.cancelled ())
            return false;
          if (!streamed.ok ())
            {
              streamed.body.append (data, size);
              return true;
            }
          aborted = !on_data (std::string_view (data, size));
          return !aborted;
        };
      }

    auto client = make_client (request);
    httplib::Result result = client.send (outbound);

    if (!result)
      {
        token.throw_if_cancelled ();
        if (result.error () == httplib::Error::Canceled && aborted)
          {
            streamed.effective_url
                = core::join_url (config_.base_url, outbound.path);
            return streamed;
          }

        const std::string message
            = "transport error: " + httplib::to_string (result.error ());
        throw core::TransportError (
            message, detail::retryable_httplib_error (result.error ()),
            static_cast<int> (result.error ()));
      }

    token.throw_if_cancelled ();

    HttpResponse response;
    response.status = result->status;
    response.headers = detail::to_headers (result->headers);
    response.body = on_data ? std::move (streamed.body) : std::move (result->body);
    response.request_id = request_id (result->headers);
    response.effective_url
        = core::join_url (config_.base_url, outbound.path);
    return response;
  }

  static std::string
  request_id (const httplib::Headers &headers)
  {
    for (const char *name : { "x-request-id", "request-id" })
      {
        const auto it = headers.find (name);
        if (it != headers.end ())
          return it->second;
      }
    return {};
  }

  core::ClientConfig config_;
  core::ParsedUrl base_;
  TransportOptions options_;
};
} // namespace openapipp::http
