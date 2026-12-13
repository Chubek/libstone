/// @file OpenAIpp/Config.hpp
/// @brief Client configuration and centralized environment loading.
#pragma once

#include <charconv>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <OpenAIpp/Environment.hpp>
#include <OpenAIpp/Error.hpp>
#include <OpenAIpp/Url.hpp>
#include <OpenAIpp/Version.hpp>

namespace openapipp::core
{
/// @brief Retry and backoff policy for transport failures.
struct RetryPolicy
{
  int max_attempts = 3;
  std::chrono::milliseconds initial_backoff{ 200 };
  std::chrono::milliseconds max_backoff{ 5000 };
  double jitter_ratio = 0.2;
  bool honor_retry_after = true;
  bool retry_mutations = false;
};

/// @brief Everything needed to construct a client.
///
/// Default construction performs no environment reads. Use
/// ClientConfig::from_environment() for the legacy environment-driven setup.
struct ClientConfig
{
  std::string base_url = std::string (kDefaultBaseUrl);
  std::string api_key;
  std::string organization;
  std::string project;
  std::string user_agent = std::string (kDefaultUserAgent);
  int timeout_seconds = 60;
  int connect_timeout_seconds = 10;
  bool verify_tls = true;
  std::string ca_bundle_path;
  RetryPolicy retry;

  /// @brief Populate a configuration from OPENAI_* environment variables.
  ///
  /// Empty variables are treated as unset. Invalid numeric or boolean values
  /// raise ConfigError rather than being silently ignored.
  static ClientConfig from_environment ()
  {
    ClientConfig config;

    if (auto value = env::get ("OPENAI_BASE_URL");
        value && !value->empty ())
      config.base_url = *value;
    else if (auto legacy = env::get ("OPENAI_BASE");
             legacy && !legacy->empty ())
      config.base_url = *legacy;

    config.api_key = env::get_or ("OPENAI_API_KEY", "");
    config.organization = env::get_or ("OPENAI_ORG_ID", "");
    config.project = env::get_or ("OPENAI_PROJECT_ID", "");

    if (auto value = env::get ("OPENAI_USER_AGENT");
        value && !value->empty ())
      config.user_agent = *value;

    if (auto value = env::get ("OPENAI_TIMEOUT_SECONDS");
        value && !value->empty ())
      config.timeout_seconds = parse_int (*value, "OPENAI_TIMEOUT_SECONDS");
    if (auto value = env::get ("OPENAI_CONNECT_TIMEOUT_SECONDS");
        value && !value->empty ())
      config.connect_timeout_seconds
          = parse_int (*value, "OPENAI_CONNECT_TIMEOUT_SECONDS");
    if (auto value = env::get ("OPENAI_VERIFY_TLS"); value && !value->empty ())
      config.verify_tls = parse_bool (*value, "OPENAI_VERIFY_TLS");
    if (auto value = env::get ("OPENAI_MAX_RETRIES"); value && !value->empty ())
      {
        const int retries = parse_int (*value, "OPENAI_MAX_RETRIES");
        if (retries < 0 || retries > 9)
          throw ConfigError ("OPENAI_MAX_RETRIES must be in 0..9");
        config.retry.max_attempts = retries + 1;
      }

    return config;
  }

  /// @brief Validate all fields; throws ConfigError or UrlError.
  void
  validate () const
  {
    const ParsedUrl parsed = parse_base_url (base_url);
    if (parsed.scheme != "http" && parsed.scheme != "https")
      throw ConfigError ("base_url scheme must be http or https");

    if (timeout_seconds < 1 || timeout_seconds > 3600)
      throw ConfigError ("timeout_seconds must be in 1..3600");
    if (connect_timeout_seconds < 1 || connect_timeout_seconds > 3600)
      throw ConfigError ("connect_timeout_seconds must be in 1..3600");

    if (retry.max_attempts < 1 || retry.max_attempts > 10)
      throw ConfigError ("retry.max_attempts must be in 1..10");
    if (retry.initial_backoff.count () < 0)
      throw ConfigError ("retry.initial_backoff must not be negative");
    if (retry.max_backoff < retry.initial_backoff)
      throw ConfigError ("retry.max_backoff must be >= initial_backoff");
    if (!(retry.jitter_ratio >= 0.0 && retry.jitter_ratio <= 1.0))
      throw ConfigError ("retry.jitter_ratio must be in [0, 1]");

    for (unsigned char c : api_key)
      if (c < 0x20 || c == 0x7f)
        throw ConfigError ("api_key contains control characters");

    if (user_agent.empty ())
      throw ConfigError ("user_agent must not be empty");
  }

private:
  static int
  parse_int (const std::string &text, std::string_view name)
  {
    int value = 0;
    const auto result = std::from_chars (text.data (),
                                         text.data () + text.size (), value);
    if (result.ec != std::errc{} || result.ptr != text.data () + text.size ())
      throw ConfigError (std::string (name) + " must be an integer");
    return value;
  }

  static bool
  parse_bool (const std::string &text, std::string_view name)
  {
    if (text == "1" || text == "true" || text == "TRUE" || text == "yes"
        || text == "on")
      return true;
    if (text == "0" || text == "false" || text == "FALSE" || text == "no"
        || text == "off")
      return false;
    throw ConfigError (std::string (name)
                       + " must be one of 1,0,true,false,yes,no,on,off");
  }
};

/// @brief Legacy spelling used by 0.1 clients.
inline ClientConfig
from_env ()
{
  return ClientConfig::from_environment ();
}
} // namespace openapipp::core
