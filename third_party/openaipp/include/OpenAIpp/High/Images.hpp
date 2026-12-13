/// @file OpenAIpp/High/Images.hpp
/// @brief Typed, non-streaming JSON image edits.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Low/Images.hpp>

namespace openapipp::high
{
/// @brief An external URL, a data URL, or an uploaded file ID.
struct ImageRef
{
  std::optional<std::string> image_url = std::nullopt;
  std::optional<std::string> file_id = std::nullopt;

  [[nodiscard]] core::json
  to_json () const
  {
    if (image_url && !image_url->empty () && !file_id)
      return { { "image_url", *image_url } };
    if (file_id && !file_id->empty () && !image_url)
      return { { "file_id", *file_id } };
    throw core::Error (core::ErrorCode::invalid_argument,
                       "image reference requires exactly one nonempty "
                       "image_url or file_id");
  }
};

/// @brief Edit one or more images by reference; omit model for the API default.
struct ImageEditRequest
{
  std::vector<ImageRef> images;
  std::string prompt;
  std::optional<std::string> model;
  std::optional<ImageRef> mask;
  std::optional<ImageRef> markup;
  /// Additional non-streaming options such as size, quality or output_format.
  core::json extra = core::json::object ();

  [[nodiscard]] core::json
  to_json () const
  {
    if (images.empty () || images.size () > 16)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "image edit requires 1 to 16 input images");
    if (prompt.empty ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "image edit requires a nonempty prompt");
    if (mask && markup)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "image edit cannot combine mask and markup");
    if (!extra.is_object ())
      throw core::Error (core::ErrorCode::invalid_argument,
                         "image edit extra options must be a JSON object");
    for (const char *key :
         { "images", "prompt", "model", "mask", "markup", "stream",
           "partial_images" })
      if (extra.contains (key))
        throw core::Error (core::ErrorCode::invalid_argument,
                           std::string ("image edit extra cannot set ") + key);

    core::json body = extra;
    body["images"] = core::json::array ();
    for (const auto &image : images)
      body["images"].push_back (image.to_json ());
    body["prompt"] = prompt;
    if (model)
      body["model"] = *model;
    if (mask)
      body["mask"] = mask->to_json ();
    if (markup)
      body["markup"] = markup->to_json ();
    return body;
  }
};

/// @brief An edited image, with the original payload in raw.
struct ImageEditResult
{
  std::string b64_json;
  std::string url;
  std::string revised_prompt;
  core::json raw;

  static ImageEditResult
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      if (!source.is_object ())
        throw core::JsonError ("expected an image edit result object");
      ImageEditResult result;
      result.b64_json = detail::optional_string (source, "b64_json");
      result.url = detail::optional_string (source, "url");
      result.revised_prompt = detail::optional_string (source, "revised_prompt");
      result.raw = source;
      return result;
    });
  }
};

/// @brief Image edit results, usage payloads and the full response in raw.
struct ImageEditResponse
{
  std::int64_t created = 0;
  std::vector<ImageEditResult> data;
  std::string background;
  std::string output_format;
  std::string size;
  std::string quality;
  std::string safety_identifier;
  core::json usage;
  core::json svg_usage;
  core::json raw;

  static ImageEditResponse
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      ImageEditResponse response;
      response.created = source.at ("created").get<std::int64_t> ();
      if (const auto data = source.find ("data"); data != source.end ())
        {
          if (!data->is_array ())
            throw core::JsonError ("expected an image edit data array");
          for (const auto &item : *data)
            response.data.push_back (ImageEditResult::from_json (item));
        }
      response.background = detail::optional_string (source, "background");
      response.output_format = detail::optional_string (source, "output_format");
      response.size = detail::optional_string (source, "size");
      response.quality = detail::optional_string (source, "quality");
      response.safety_identifier
          = detail::optional_string (source, "safety_identifier");
      response.usage = source.value ("usage", core::json{});
      response.svg_usage = source.value ("svg_usage", core::json{});
      response.raw = source;
      return response;
    });
  }
};

/// @brief Send a JSON image edit. References are passed through to the API.
inline ImageEditResponse
images_edit (low::HttpClient &http, const ImageEditRequest &request)
{
  return ImageEditResponse::from_json (core::json_parse (
      low::images_edit_json (http, core::json_dump (request.to_json ()))));
}
} // namespace openapipp::high
