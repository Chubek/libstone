/// @file OpenAIpp/Json.hpp
/// @brief Locale-independent JSON helpers on top of nlohmann::json.
#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include <nlohmann/json.hpp>

#include <OpenAIpp/Error.hpp>

namespace openapipp::core
{
/// @brief JSON value type used throughout the public API.
using json = nlohmann::json;

/// @brief Escape a string for inclusion in a JSON document (no quotes).
inline std::string
json_escape (std::string_view value)
{
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve (value.size () + 2);
  for (unsigned char c : value)
    {
      switch (c)
        {
        case '"':
          out += "\\\"";
          break;
        case '\\':
          out += "\\\\";
          break;
        case '\b':
          out += "\\b";
          break;
        case '\f':
          out += "\\f";
          break;
        case '\n':
          out += "\\n";
          break;
        case '\r':
          out += "\\r";
          break;
        case '\t':
          out += "\\t";
          break;
        default:
          if (c < 0x20)
            {
              out += "\\u00";
              out.push_back (hex[c >> 4]);
              out.push_back (hex[c & 0x0f]);
            }
          else
            out.push_back (static_cast<char> (c));
        }
    }
  return out;
}

/// @brief Quote and escape a string as a JSON string literal.
inline std::string
json_string (std::string_view value)
{
  std::string out;
  out.reserve (value.size () + 2);
  out.push_back ('"');
  out += json_escape (value);
  out.push_back ('"');
  return out;
}

/// @brief Serialize a finite double without consulting the C++ locale.
/// @throws JsonError if @p value is NaN or infinite.
inline std::string
json_number (double value)
{
  if (!std::isfinite (value))
    throw JsonError ("JSON number must be finite");

  char buffer[64];
  const auto result = std::to_chars (buffer, buffer + sizeof buffer, value,
                                     std::chars_format::general);
  if (result.ec != std::errc{})
    throw JsonError ("failed to format JSON number");
  return std::string (buffer, result.ptr);
}

/// @brief Reject NaN and infinity anywhere inside a JSON value.
inline void
validate_finite (const json &value)
{
  if (value.is_number_float ())
    {
      if (!std::isfinite (value.get<double> ()))
        throw JsonError ("JSON document contains a non-finite number");
      return;
    }
  if (value.is_array ())
    {
      for (const auto &element : value)
        validate_finite (element);
      return;
    }
  if (value.is_object ())
    for (const auto &item : value.items ())
      validate_finite (item.value ());
}

/// @brief Serialize JSON deterministically, rejecting non-finite numbers.
inline std::string
json_dump (const json &value, int indent = -1)
{
  validate_finite (value);
  try
    {
      return value.dump (indent, ' ', false, json::error_handler_t::strict);
    }
  catch (const std::exception &error)
    {
      throw JsonError (std::string ("failed to serialize JSON: ")
                       + error.what ());
    }
}

/// @brief Parse JSON, converting parser failures into JsonError.
inline json
json_parse (std::string_view text)
{
  try
    {
      json value = json::parse (text.begin (), text.end (), nullptr, false);
      if (value.is_discarded ())
        throw JsonError ("malformed JSON document");
      return value;
    }
  catch (const JsonError &)
    {
      throw;
    }
  catch (const std::exception &error)
    {
      throw JsonError (std::string ("failed to parse JSON: ") + error.what ());
    }
}

/// @brief Render a name/value pair as a JSON object member.
inline std::string
json_field (std::string_view name, const json &value)
{
  return json_string (name) + ":" + json_dump (value);
}

/// @brief A pre-serialized object member (legacy helper).
struct JsonField
{
  std::string name;
  std::string value_json;
};

/// @brief Build an object from pre-serialized members (legacy helper).
inline std::string
json_object (std::initializer_list<JsonField> fields)
{
  std::string out = "{";
  bool first = true;
  for (const auto &field : fields)
    {
      if (field.name.empty () || field.value_json.empty ())
        continue;
      if (!first)
        out.push_back (',');
      first = false;
      out += json_string (field.name);
      out.push_back (':');
      out += field.value_json;
    }
  out.push_back ('}');
  return out;
}

/// @brief Build a string array (legacy helper).
inline std::string
json_array (const std::vector<std::string> &values)
{
  std::string out = "[";
  bool first = true;
  for (const auto &value : values)
    {
      if (!first)
        out.push_back (',');
      first = false;
      out += json_string (value);
    }
  out.push_back (']');
  return out;
}
} // namespace openapipp::core
