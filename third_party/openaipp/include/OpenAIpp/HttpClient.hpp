/// @file OpenAIpp/HttpClient.hpp
/// @brief Retrying transport decorator and the HTTP-level client.
#pragma once

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <ctime>
#include <functional>
#include <iomanip>
#include <locale>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <OpenAIpp/Config.hpp>
#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/HttpTransport.hpp>
#include <OpenAIpp/Json.hpp>
#include <OpenAIpp/Transport.hpp>
#include <OpenAIpp/Url.hpp>

namespace openapipp::http
{
using SleepFn = std::function<void (std::chrono::milliseconds)>;
using JitterFn = std::function<double ()>;

namespace detail
{
inline bool
retryable_status (int status) noexcept
{
  return status == 408 || status == 409 || status == 429
         || (status >= 500 && status <= 599);
}

inline bool
idempotent (HttpMethod method) noexcept
{
  return method == HttpMethod::get || method == HttpMethod::head
         || method == HttpMethod::put || method == HttpMethod::del
         || method == HttpMethod::options;
}

inline std::optional<std::chrono::seconds>
parse_retry_after (std::string_view value)
{
  while (!value.empty () && (value.front () == ' ' || value.front () == '\t'))
    value.remove_prefix (1);
  while (!value.empty () && (value.back () == ' ' || value.back () == '\t'))
    value.remove_suffix (1);
  if (value.empty ())
    return std::nullopt;

  int seconds = 0;
  const auto result = std::from_chars (value.data (),
                                       value.data () + value.size (), seconds);
  if (result.ec == std::errc{}
      && result.ptr == value.data () + value.size () && seconds >= 0)
    return std::chrono::seconds (seconds);

  std::tm tm{};
  std::istringstream input{ std::string (value) };
  input.imbue (std::locale::classic ());
  input >> std::get_time (&tm, "%a, %d %b %Y %H:%M:%S GMT");
  if (input.fail ())
    return std::nullopt;
#ifdef _WIN32
  const std::time_t when = _mkgmtime (&tm);
#else
  const std::time_t when = timegm (&tm);
#endif
  if (when == static_cast<std::time_t> (-1))
    return std::nullopt;
  const std::time_t now = std::time (nullptr);
  return std::chrono::seconds (when > now ? when - now : 0);
}

inline double
default_jitter ()
{
  static thread_local std::mt19937 generator{ std::random_device{}() };
  std::uniform_real_distribution<double> distribution (0.0, 1.0);
  return distribution (generator);
}
} // namespace detail

/// @brief Transport decorator implementing bounded retries with backoff.
class RetryingTransport final : public Transport
{
public:
  RetryingTransport (std::shared_ptr<Transport> inner,
                     core::RetryPolicy policy, SleepFn sleep = {},
                     JitterFn jitter = {})
      : inner_ (std::move (inner)), policy_ (policy),
        sleep_ (std::move (sleep)), jitter_ (std::move (jitter))
  {
    if (!inner_)
      throw core::ConfigError ("RetryingTransport requires an inner transport");
  }

  HttpResponse
  send (const HttpRequest &request,
        const core::CancellationToken &token) override
  {
    const int attempts = std::max (1, policy_.max_attempts);
    for (int attempt = 1;; ++attempt)
      {
        token.throw_if_cancelled ();
        HttpResponse response;
        try
          {
            response = inner_->send (request, token);
          }
        catch (const core::TransportError &error)
          {
            if (!error.retryable () || attempt >= attempts
                || !may_retry (request.method))
              throw;
            wait (attempt, std::nullopt, token);
            continue;
          }

        if (response.ok () || !detail::retryable_status (response.status)
            || attempt >= attempts || !may_retry (request.method))
          return response;

        wait (attempt, response, token);
      }
  }

  HttpResponse
  send_stream (
      const HttpRequest &request,
      const std::function<bool (std::string_view)> &on_data,
      const core::CancellationToken &token) override
  {
    const int attempts = std::max (1, policy_.max_attempts);
    for (int attempt = 1;; ++attempt)
      {
        token.throw_if_cancelled ();
        std::atomic<bool> delivered{ false };
        auto forwarding = [&] (std::string_view chunk) {
          delivered.store (true, std::memory_order_release);
          return on_data ? on_data (chunk) : true;
        };
        try
          {
            return inner_->send_stream (request, forwarding, token);
          }
        catch (const core::TransportError &error)
          {
            if (!error.retryable () || attempt >= attempts
                || delivered.load (std::memory_order_acquire)
                || !may_retry (request.method))
              throw;
            wait (attempt, std::nullopt, token);
          }
      }
  }

private:
  bool
  may_retry (HttpMethod method) const
  {
    return detail::idempotent (method) || policy_.retry_mutations;
  }

  std::chrono::milliseconds
  backoff (int attempt) const
  {
    auto delay = policy_.initial_backoff;
    for (int i = 1; i < attempt; ++i)
      {
        delay *= 2;
        if (delay >= policy_.max_backoff)
          return policy_.max_backoff;
      }
    const double factor
        = 1.0 + policy_.jitter_ratio * ((jitter_ ? jitter_ () : detail::default_jitter ()) * 2.0 - 1.0);
    const auto scaled = std::chrono::milliseconds (
        static_cast<std::chrono::milliseconds::rep> (
            static_cast<double> (delay.count ()) * std::max (0.0, factor)));
    return std::min (scaled, policy_.max_backoff);
  }

  void
  wait (int attempt, const std::optional<HttpResponse> &response,
        const core::CancellationToken &token)
  {
    std::chrono::milliseconds delay = backoff (attempt);
    if (policy_.honor_retry_after && response)
      {
        if (auto retry_after = detail::parse_retry_after (
                response->header ("Retry-After")))
          delay = *retry_after;
      }

    if (sleep_)
      {
        sleep_ (delay);
        token.throw_if_cancelled ();
        return;
      }

    auto remaining = delay;
    while (remaining.count () > 0)
      {
        token.throw_if_cancelled ();
        const auto slice = std::min (remaining, std::chrono::milliseconds (100));
        std::this_thread::sleep_for (slice);
        remaining -= slice;
      }
  }

  std::shared_ptr<Transport> inner_;
  core::RetryPolicy policy_;
  SleepFn sleep_;
  JitterFn jitter_;
};

/// @brief HTTP client that applies configuration, headers and error mapping.
class Client
{
public:
  explicit Client (core::ClientConfig config,
                   std::shared_ptr<Transport> transport = {})
      : config_ (std::move (config)),
        base_ (core::parse_base_url (config_.base_url))
  {
    config_.validate ();
    if (transport)
      transport_ = std::move (transport);
    else
      {
        auto direct = std::make_shared<HttplibTransport> (config_);
        if (config_.retry.max_attempts > 1)
          transport_ = std::make_shared<RetryingTransport> (
              std::move (direct), config_.retry);
        else
          transport_ = std::move (direct);
      }
  }

  [[nodiscard]] const core::ClientConfig &
  config () const noexcept
  {
    return config_;
  }

  [[nodiscard]] const core::ParsedUrl &
  base () const noexcept
  {
    return base_;
  }

  [[nodiscard]] std::shared_ptr<Transport>
  transport () const noexcept
  {
    return transport_;
  }

  [[nodiscard]] Headers
  default_headers (bool json_body) const
  {
    Headers headers;
    if (!config_.user_agent.empty ())
      headers.push_back ({ "User-Agent", config_.user_agent });
    headers.push_back ({ "Accept", "application/json" });
    if (!config_.api_key.empty ())
      headers.push_back ({ "Authorization", "Bearer " + config_.api_key });
    if (!config_.organization.empty ())
      headers.push_back ({ "OpenAI-Organization", config_.organization });
    if (!config_.project.empty ())
      headers.push_back ({ "OpenAI-Project", config_.project });
    if (json_body)
      headers.push_back ({ "Content-Type", "application/json" });
    return headers;
  }

  HttpResponse
  request (const HttpRequest &request,
           const core::CancellationToken &token = {})
  {
    return transport_->send (prepare (request), token);
  }

  HttpResponse
  request (HttpMethod method, std::string path,
           Body body = Body::none (), core::QueryParams query = {},
           Headers headers = {}, const core::CancellationToken &token = {})
  {
    HttpRequest request;
    request.method = method;
    request.path = std::move (path);
    request.body = std::move (body);
    request.query = std::move (query);
    request.headers = std::move (headers);
    return this->request (request, token);
  }

  HttpResponse
  stream (const HttpRequest &request,
          const std::function<bool (std::string_view)> &on_data,
          const core::CancellationToken &token = {})
  {
    return transport_->send_stream (prepare (request), on_data, token);
  }

  std::string
  request_text (HttpMethod method, std::string path,
                Body body = Body::none (), core::QueryParams query = {},
                Headers headers = {},
                const core::CancellationToken &token = {})
  {
    HttpRequest request;
    request.method = method;
    request.path = std::move (path);
    request.body = std::move (body);
    request.query = std::move (query);
    request.headers = std::move (headers);
    return request_text (request, token);
  }

  std::string
  request_text (const HttpRequest &request,
                const core::CancellationToken &token = {})
  {
    auto response = this->request (request, token);
    if (!response.ok ())
      throw make_api_error (response);
    return response.body;
  }

  core::json
  request_json (HttpMethod method, std::string path,
                Body body = Body::none (), core::QueryParams query = {},
                Headers headers = {},
                const core::CancellationToken &token = {})
  {
    HttpRequest request;
    request.method = method;
    request.path = std::move (path);
    request.body = std::move (body);
    request.query = std::move (query);
    request.headers = std::move (headers);
    return request_json (request, token);
  }

  core::json
  request_json (const HttpRequest &request,
                const core::CancellationToken &token = {})
  {
    auto response = this->request (request, token);
    if (!response.ok ())
      throw make_api_error (response);
    if (response.body.empty ())
      return core::json (nullptr);
    return core::json_parse (response.body);
  }

  static core::ApiError
  make_api_error (const HttpResponse &response)
  {
    std::string message = "HTTP status " + std::to_string (response.status);
    std::string type;
    std::string code;
    std::string api_message;

    if (!response.body.empty ())
      {
        try
          {
            const auto payload = core::json_parse (response.body);
            auto error = payload.find ("error");
            if (error != payload.end () && error->is_object ())
              {
                if (error->contains ("message") && error->at ("message").is_string ())
                  api_message = error->at ("message").get<std::string> ();
                if (error->contains ("type") && error->at ("type").is_string ())
                  type = error->at ("type").get<std::string> ();
                if (error->contains ("code") && error->at ("code").is_string ())
                  code = error->at ("code").get<std::string> ();
                if (!api_message.empty ())
                  message = api_message;
              }
          }
        catch (const core::JsonError &)
          {
          }
      }

    core::ApiError error (message, response.status, response.body,
                          response.request_id, type, code, api_message);
    if (auto retry_after
        = detail::parse_retry_after (response.header ("Retry-After")))
      error.set_retry_after (retry_after);
    return error;
  }

private:
  HttpRequest
  prepare (HttpRequest request) const
  {
    if (request.path.empty ())
      request.path = "/";
    else if (request.path.front () != '/')
      request.path.insert (request.path.begin (), '/');

    const bool json_body
        = std::holds_alternative<core::json> (request.body.value);
    Headers merged = default_headers (json_body);
    for (const auto &header : request.headers)
      {
        bool replaced = false;
        for (auto &existing : merged)
          if (detail::equals_ci (existing.name, header.name))
            {
              existing.value = header.value;
              replaced = true;
              break;
            }
        if (!replaced)
          merged.push_back (header);
      }
    request.headers = std::move (merged);
    return request;
  }

  core::ClientConfig config_;
  core::ParsedUrl base_;
  std::shared_ptr<Transport> transport_;
};
} // namespace openapipp::http
