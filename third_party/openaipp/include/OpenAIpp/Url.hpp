/// @file OpenAIpp/Url.hpp
/// @brief RFC 3986 oriented URL parsing, joining and encoding.
#pragma once

#include <charconv>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <OpenAIpp/Error.hpp>

namespace openapipp::core
{
/// @brief Decomposed absolute base URL.
struct ParsedUrl
{
  std::string scheme;    ///< Lowercase scheme, "http" or "https".
  std::string host;      ///< Host without IPv6 brackets, lowercase.
  int port = 0;          ///< Explicit port or scheme default.
  std::string base_path; ///< "" or a path beginning with '/', no trailing '/'.
  bool ipv6 = false;     ///< True when the authority used [brackets].
};

/// @brief A single query parameter (raw, unencoded name and value).
struct QueryParam
{
  std::string name;
  std::string value;
};

/// @brief Ordered query parameters; repeated names are allowed.
using QueryParams = std::vector<QueryParam>;

namespace detail
{
inline bool
is_ascii_alpha (unsigned char c) noexcept
{
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

inline bool
is_ascii_digit (unsigned char c) noexcept
{
  return c >= '0' && c <= '9';
}

inline char
ascii_lower (char c) noexcept
{
  return (c >= 'A' && c <= 'Z') ? static_cast<char> (c - 'A' + 'a') : c;
}

inline bool
is_unreserved (unsigned char c) noexcept
{
  return is_ascii_alpha (c) || is_ascii_digit (c) || c == '-' || c == '.'
         || c == '_' || c == '~';
}

inline bool
is_control_or_space (unsigned char c) noexcept
{
  return c <= 0x20 || c == 0x7f;
}

inline bool
valid_scheme (std::string_view scheme) noexcept
{
  if (scheme.empty () || !is_ascii_alpha (static_cast<unsigned char> (scheme[0])))
    return false;
  for (char c : scheme)
    if (!(is_ascii_alpha (static_cast<unsigned char> (c))
          || is_ascii_digit (static_cast<unsigned char> (c)) || c == '+'
          || c == '-' || c == '.'))
      return false;
  return true;
}

inline bool
valid_host_char (unsigned char c) noexcept
{
  return is_ascii_alpha (c) || is_ascii_digit (c) || c == '-' || c == '.'
         || c == '_';
}

inline bool
valid_ipv6_literal (std::string_view host) noexcept
{
  if (host.empty ())
    return false;
  bool colon = false;
  for (char c : host)
    {
      const auto uc = static_cast<unsigned char> (c);
      if (c == ':')
        colon = true;
      else if (!(is_ascii_digit (uc) || (c >= 'a' && c <= 'f')
                 || (c >= 'A' && c <= 'F') || c == '.'))
        return false;
    }
  return colon;
}

inline int
parse_port (std::string_view text)
{
  if (text.empty ())
    throw UrlError ("base_url has an empty port");
  if (text.size () > 5)
    throw UrlError ("base_url port must be in 1..65535");
  for (char c : text)
    if (!is_ascii_digit (static_cast<unsigned char> (c)))
      throw UrlError ("base_url port must contain digits only");

  int value = 0;
  const auto result
      = std::from_chars (text.data (), text.data () + text.size (), value);
  if (result.ec != std::errc{} || result.ptr != text.data () + text.size ())
    throw UrlError ("base_url port must be an integer");
  if (value <= 0 || value > 65535)
    throw UrlError ("base_url port must be in 1..65535");
  return value;
}
} // namespace detail

/// @brief Parse an absolute base URL into its components.
///
/// Supported forms: `https://host`, `https://host:8443/v1`,
/// `http://[::1]:8080/v1`. Credentials, query strings and fragments are
/// rejected; percent-encoded paths are preserved as written.
inline ParsedUrl
parse_base_url (std::string_view base_url)
{
  if (base_url.empty ())
    throw UrlError ("base_url must not be empty");

  for (char c : base_url)
    if (detail::is_control_or_space (static_cast<unsigned char> (c)))
      throw UrlError ("base_url must not contain whitespace or control bytes");

  const auto scheme_end = base_url.find ("://");
  if (scheme_end == std::string_view::npos)
    throw UrlError ("base_url must contain a scheme such as https://");

  const std::string scheme_original (base_url.substr (0, scheme_end));
  if (!detail::valid_scheme (scheme_original))
    throw UrlError ("base_url has an invalid scheme");

  std::string scheme;
  scheme.reserve (scheme_original.size ());
  for (char c : scheme_original)
    scheme.push_back (detail::ascii_lower (c));
  if (scheme != "http" && scheme != "https")
    throw UrlError ("unsupported URL scheme: " + scheme);

  auto rest = base_url.substr (scheme_end + 3);
  if (rest.empty ())
    throw UrlError ("base_url host is empty");

  if (rest.find ('#') != std::string_view::npos)
    throw UrlError ("base_url must not contain a fragment");
  if (rest.find ('?') != std::string_view::npos)
    throw UrlError ("base_url must not contain a query string");
  if (rest.find ('@') != std::string_view::npos)
    throw UrlError ("base_url must not contain credentials");

  const auto slash = rest.find ('/');
  const auto authority = (slash == std::string_view::npos)
                             ? rest
                             : rest.substr (0, slash);

  ParsedUrl out;
  out.scheme = std::move (scheme);

  std::string_view hostport = authority;
  if (!hostport.empty () && hostport.front () == '[')
    {
      const auto close = hostport.find (']');
      if (close == std::string_view::npos)
        throw UrlError ("base_url has an unterminated IPv6 literal");
      const auto literal = hostport.substr (1, close - 1);
      if (!detail::valid_ipv6_literal (literal))
        throw UrlError ("base_url has an invalid IPv6 literal");
      out.host.assign (literal);
      for (char &c : out.host)
        c = detail::ascii_lower (c);
      out.ipv6 = true;
      const auto after = hostport.substr (close + 1);
      if (!after.empty ())
        {
          if (after.front () != ':')
            throw UrlError ("base_url has unexpected text after IPv6 literal");
          out.port = detail::parse_port (after.substr (1));
        }
    }
  else
    {
      const auto colon = hostport.rfind (':');
      std::string_view host = hostport;
      if (colon != std::string_view::npos)
        {
          if (hostport.find (':') != colon)
            throw UrlError (
                "base_url has an unbracketed IPv6 literal; use [address]");
          host = hostport.substr (0, colon);
          out.port = detail::parse_port (hostport.substr (colon + 1));
        }
      if (host.empty ())
        throw UrlError ("base_url host is empty");
      out.host.assign (host);
      for (char &c : out.host)
        c = detail::ascii_lower (c);
    }

  if (out.host.empty ())
    throw UrlError ("base_url host is empty");
  for (char c : out.host)
    if (!out.ipv6 && !detail::valid_host_char (static_cast<unsigned char> (c)))
      throw UrlError ("base_url contains an invalid host character");

  if (out.port == 0)
    out.port = (out.scheme == "https") ? 443 : 80;

  if (slash != std::string_view::npos)
    {
      out.base_path.assign (rest.substr (slash));
      while (!out.base_path.empty () && out.base_path.back () == '/')
        out.base_path.pop_back ();
      if (out.base_path == "/")
        out.base_path.clear ();
      if (!out.base_path.empty () && out.base_path.front () != '/')
        throw UrlError ("base_url path must begin with '/'");
    }

  return out;
}

/// @brief Percent-encode a query component (RFC 3986 unreserved set only).
inline std::string
url_encode (std::string_view value)
{
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve (value.size () * 3);
  for (unsigned char c : value)
    {
      if (detail::is_unreserved (c))
        out.push_back (static_cast<char> (c));
      else
        {
          out.push_back ('%');
          out.push_back (hex[(c >> 4) & 0x0f]);
          out.push_back (hex[c & 0x0f]);
        }
    }
  return out;
}

/// @brief Percent-encode a single path segment; '/' is encoded as %2F.
inline std::string
url_encode_path_segment (std::string_view value)
{
  return url_encode (value);
}

/// @brief Join a base path and a request path with exactly one slash.
///
/// The request path may carry its own query string. No dot-segment
/// normalization is performed; callers must pass already-encoded segments.
inline std::string
join_path (std::string_view base_path, std::string_view path)
{
  std::string_view base = base_path;
  while (!base.empty () && base.back () == '/')
    base.remove_suffix (1);
  std::string_view tail = path;
  while (!tail.empty () && tail.front () == '/')
    tail.remove_prefix (1);

  std::string out (base);
  if (!tail.empty () || out.empty ())
    {
      out.push_back ('/');
      out.append (tail);
    }
  if (out.empty ())
    out = "/";
  return out;
}

/// @brief Append encoded query parameters to a path.
inline std::string
append_query (std::string path, const QueryParams &params)
{
  bool needs_separator = true;
  if (path.empty ())
    path = "/";
  if (path.back () == '?' || path.back () == '&')
    needs_separator = false;

  bool first = true;
  for (const auto &param : params)
    {
      if (param.name.empty ())
        continue;
      if (first && needs_separator)
        path.push_back (path.find ('?') == std::string::npos ? '?' : '&');
      else if (!first)
        path.push_back ('&');
      first = false;
      path += url_encode (param.name);
      path.push_back ('=');
      path += url_encode (param.value);
    }
  return path;
}

/// @brief Build the absolute URL for a request path against a base URL.
inline std::string
join_url (std::string_view base_url, std::string_view path)
{
  const ParsedUrl base = parse_base_url (base_url);
  std::string authority = base.scheme + "://";
  if (base.ipv6)
    authority += "[" + base.host + "]";
  else
    authority += base.host;
  const int default_port = (base.scheme == "https") ? 443 : 80;
  if (base.port != default_port)
    authority += ":" + std::to_string (base.port);
  return authority + join_path (base.base_path, path);
}
} // namespace openapipp::core
