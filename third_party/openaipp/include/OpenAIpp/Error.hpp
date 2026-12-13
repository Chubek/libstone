/// @file OpenAIpp/Error.hpp
/// @brief Structured exception hierarchy shared by every abstraction layer.
#pragma once

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace openapipp::core
{
/// @brief Machine-readable error category.
enum class ErrorCode
{
  configuration,
  invalid_argument,
  invalid_url,
  json,
  transport,
  cancelled,
  api,
  stream,
  internal
};

/// @brief Base class for every library exception.
class Error : public std::runtime_error
{
public:
  Error (ErrorCode code, std::string message)
      : std::runtime_error (std::move (message)), code_ (code)
  {
  }

  /// @brief The error category.
  [[nodiscard]] ErrorCode
  code () const noexcept
  {
    return code_;
  }

private:
  ErrorCode code_;
};

/// @brief Invalid client configuration.
class ConfigError final : public Error
{
public:
  explicit ConfigError (std::string message)
      : Error (ErrorCode::configuration, std::move (message))
  {
  }
};

/// @brief Invalid URL or URL component.
class UrlError final : public Error
{
public:
  explicit UrlError (std::string message)
      : Error (ErrorCode::invalid_url, std::move (message))
  {
  }
};

/// @brief Malformed, unsupported, or non-finite JSON.
class JsonError final : public Error
{
public:
  explicit JsonError (std::string message)
      : Error (ErrorCode::json, std::move (message))
  {
  }
};

/// @brief The caller cancelled the operation.
class CancelledError final : public Error
{
public:
  explicit CancelledError (std::string message = "operation cancelled")
      : Error (ErrorCode::cancelled, std::move (message))
  {
  }
};

/// @brief Server-sent-event or streaming protocol failure.
class StreamError final : public Error
{
public:
  explicit StreamError (std::string message)
      : Error (ErrorCode::stream, std::move (message))
  {
  }
};

/// @brief Failure below the HTTP status layer (connect, TLS, timeout, ...).
class TransportError final : public Error
{
public:
  TransportError (std::string message, bool retryable,
                  int transport_code = 0)
      : Error (ErrorCode::transport, std::move (message)),
        retryable_ (retryable), transport_code_ (transport_code)
  {
  }

  /// @brief Whether a retry may succeed without changing the request.
  [[nodiscard]] bool
  retryable () const noexcept
  {
    return retryable_;
  }

  /// @brief Numeric transport error code (cpp-httplib value, 0 if unknown).
  [[nodiscard]] int
  transport_code () const noexcept
  {
    return transport_code_;
  }

private:
  bool retryable_;
  int transport_code_;
};

/// @brief Non-2xx HTTP response returned by the OpenAI API.
class ApiError : public Error
{
public:
  ApiError (std::string message, int status, std::string body,
            std::string request_id = {}, std::string api_type = {},
            std::string api_code = {}, std::string api_message = {})
      : Error (ErrorCode::api, std::move (message)), status_ (status),
        body_ (std::move (body)), request_id_ (std::move (request_id)),
        api_type_ (std::move (api_type)), api_code_ (std::move (api_code)),
        api_message_ (std::move (api_message))
  {
  }

  [[nodiscard]] int
  status () const noexcept
  {
    return status_;
  }

  [[nodiscard]] const std::string &
  body () const noexcept
  {
    return body_;
  }

  [[nodiscard]] const std::string &
  request_id () const noexcept
  {
    return request_id_;
  }

  [[nodiscard]] const std::string &
  api_type () const noexcept
  {
    return api_type_;
  }

  [[nodiscard]] const std::string &
  api_code () const noexcept
  {
    return api_code_;
  }

  [[nodiscard]] const std::string &
  api_message () const noexcept
  {
    return api_message_;
  }

  [[nodiscard]] std::optional<std::chrono::seconds>
  retry_after () const noexcept
  {
    return retry_after_;
  }

  void
  set_retry_after (std::optional<std::chrono::seconds> value) noexcept
  {
    retry_after_ = value;
  }

  /// @brief 408, 409, 429 and 5xx responses may be retried safely.
  [[nodiscard]] bool
  retryable () const noexcept
  {
    return status_ == 408 || status_ == 409 || status_ == 429
           || (status_ >= 500 && status_ <= 599);
  }

private:
  int status_;
  std::string body_;
  std::string request_id_;
  std::string api_type_;
  std::string api_code_;
  std::string api_message_;
  std::optional<std::chrono::seconds> retry_after_;
};
} // namespace openapipp::core
