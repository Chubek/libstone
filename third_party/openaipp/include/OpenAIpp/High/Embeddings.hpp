/// @file OpenAIpp/High/Embeddings.hpp
/// @brief Typed embedding requests and responses, including base64 decoding.
#pragma once

#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <OpenAIpp/High/Common.hpp>

namespace openapipp::high
{
using EmbeddingInput
    = std::variant<std::string, std::vector<std::string>,
                   std::vector<int>, std::vector<std::vector<int>>>;

struct EmbeddingRequest
{
  std::string model;
  EmbeddingInput input = std::string{};
  std::optional<int> dimensions;
  std::optional<std::string> encoding_format;
  std::optional<std::string> user;
  core::json extra = core::json::object ();

  void
  validate () const
  {
    if (model.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "embedding request requires a model");
    std::visit ([] (const auto &value) {
      if (value.empty ())
        throw core::Error (core::ErrorCode::invalid_argument,
                           "embedding request requires non-empty input");
      using T = std::decay_t<decltype (value)>;
      if constexpr (!std::is_same_v<T, std::string>)
        {
          if (value.size () > 2048)
            throw core::Error (core::ErrorCode::invalid_argument,
                               "embedding input array exceeds 2048 elements");
          if constexpr (std::is_same_v<T, std::vector<std::string>>
                        || std::is_same_v<T, std::vector<std::vector<int>>>)
            for (const auto &item : value)
              if (item.empty ())
                throw core::Error (core::ErrorCode::invalid_argument,
                                   "embedding inputs must not be empty");
        }
    }, input);
    if (dimensions && *dimensions < 1)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "embedding dimensions must be positive");
    if (encoding_format && *encoding_format != "float"
        && *encoding_format != "base64")
      throw core::Error (core::ErrorCode::invalid_argument,
                         "embedding encoding_format must be float or base64");
  }

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = core::json::object ();
    body["model"] = model;
    if (std::holds_alternative<std::string> (input))
      body["input"] = std::get<std::string> (input);
    else if (std::holds_alternative<std::vector<std::string>> (input))
      body["input"] = std::get<std::vector<std::string>> (input);
    else if (std::holds_alternative<std::vector<int>> (input))
      body["input"] = std::get<std::vector<int>> (input);
    else
      body["input"] = std::get<std::vector<std::vector<int>>> (input);
    if (dimensions)
      body["dimensions"] = *dimensions;
    if (encoding_format)
      body["encoding_format"] = *encoding_format;
    if (user)
      body["user"] = *user;
    for (const auto &item : extra.items ())
      body[item.key ()] = item.value ();
    return body;
  }

  static EmbeddingRequest
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      EmbeddingRequest request;
      request.model = source.value ("model", "");
      if (source.contains ("input"))
        {
          const auto &input = source.at ("input");
          if (input.is_string ())
            request.input = input.get<std::string> ();
          else if (input.is_array () && !input.empty ()
                   && input.front ().is_string ())
            request.input = input.get<std::vector<std::string>> ();
          else if (input.is_array () && !input.empty ()
                   && input.front ().is_number_integer ())
            request.input = input.get<std::vector<int>> ();
          else
            request.input
                = input.get<std::vector<std::vector<int>>> ();
        }
      if (source.contains ("dimensions"))
        request.dimensions = source.at ("dimensions").get<int> ();
      if (source.contains ("encoding_format"))
        request.encoding_format
            = source.at ("encoding_format").get<std::string> ();
      if (source.contains ("user"))
        request.user = source.at ("user").get<std::string> ();
      request.extra = source;
      for (const char *key :
           { "model", "input", "dimensions", "encoding_format", "user" })
        request.extra.erase (key);
      return request;
    });
  }
};

inline void
to_json (core::json &target, const EmbeddingRequest &request)
{
  target = request.to_json ();
}

inline void
from_json (const core::json &source, EmbeddingRequest &request)
{
  request = EmbeddingRequest::from_json (source);
}

namespace detail
{
inline std::vector<unsigned char>
base64_decode (std::string_view text)
{
  auto value = [] (char c) -> int {
    if (c >= 'A' && c <= 'Z')
      return c - 'A';
    if (c >= 'a' && c <= 'z')
      return c - 'a' + 26;
    if (c >= '0' && c <= '9')
      return c - '0' + 52;
    if (c == '+')
      return 62;
    if (c == '/')
      return 63;
    return -1;
  };

  std::vector<unsigned char> out;
  out.reserve (text.size () * 3 / 4);
  std::uint32_t accumulator = 0;
  int bits = 0;
  for (char c : text)
    {
      if (c == '=')
        break;
      const int decoded = value (c);
      if (decoded < 0)
        continue;
      accumulator = (accumulator << 6) | static_cast<std::uint32_t> (decoded);
      bits += 6;
      if (bits >= 8)
        {
          bits -= 8;
          out.push_back (
              static_cast<unsigned char> ((accumulator >> bits) & 0xff));
        }
    }
  return out;
}

inline std::vector<float>
decode_float32_base64 (std::string_view text)
{
  const auto bytes = base64_decode (text);
  if (bytes.size () % 4 != 0)
    throw core::JsonError ("base64 embedding length is not a multiple of 4");
  std::vector<float> out;
  out.reserve (bytes.size () / 4);
  for (std::size_t i = 0; i < bytes.size (); i += 4)
    {
      const std::uint32_t bits
          = static_cast<std::uint32_t> (bytes[i])
            | (static_cast<std::uint32_t> (bytes[i + 1]) << 8)
            | (static_cast<std::uint32_t> (bytes[i + 2]) << 16)
            | (static_cast<std::uint32_t> (bytes[i + 3]) << 24);
      float value = 0.0f;
      static_assert (sizeof (float) == sizeof (bits));
      std::memcpy (&value, &bits, sizeof value);
      out.push_back (value);
    }
  return out;
}
} // namespace detail

struct Embedding
{
  int index = 0;
  std::string object;
  std::vector<float> embedding;
  core::json raw;

  static Embedding
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Embedding embedding;
      embedding.index = source.value ("index", 0);
      embedding.object = source.value ("object", "embedding");
      if (source.contains ("embedding"))
        {
          if (source.at ("embedding").is_array ())
            embedding.embedding
                = source.at ("embedding").get<std::vector<float>> ();
          else if (source.at ("embedding").is_string ())
            embedding.embedding = detail::decode_float32_base64 (
                source.at ("embedding").get<std::string> ());
        }
      embedding.raw = source;
      return embedding;
    });
  }
};

struct EmbeddingResponse
{
  std::string object;
  std::string model;
  std::vector<Embedding> data;
  std::optional<Usage> usage;
  core::json raw;

  static EmbeddingResponse
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      EmbeddingResponse response;
      response.object = source.value ("object", "list");
      response.model = source.value ("model", "");
      if (source.contains ("data"))
        for (const auto &item : source.at ("data"))
          response.data.push_back (Embedding::from_json (item));
      if (source.contains ("usage") && source.at ("usage").is_object ())
        response.usage = Usage::from_json (source.at ("usage"));
      response.raw = source;
      return response;
    });
  }
};

inline void
from_json (const core::json &source, Embedding &embedding)
{
  embedding = Embedding::from_json (source);
}

inline void
to_json (core::json &target, const Embedding &embedding)
{
  target = { { "object", embedding.object },
             { "index", embedding.index },
             { "embedding", embedding.embedding } };
}

inline void
to_json (core::json &target, const EmbeddingResponse &response)
{
  target = { { "object", response.object }, { "model", response.model } };
  target["data"] = core::json::array ();
  for (const auto &item : response.data)
    target["data"].push_back (core::json (item));
  if (response.usage)
    target["usage"] = *response.usage;
}

inline void
from_json (const core::json &source, EmbeddingResponse &response)
{
  response = EmbeddingResponse::from_json (source);
}
} // namespace openapipp::high
