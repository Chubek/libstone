/// @file OpenAIpp/High/Uploads.hpp
/// @brief Typed multipart Uploads API.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <OpenAIpp/High/Files.hpp>
#include <OpenAIpp/Low/Uploads.hpp>

namespace openapipp::high
{
enum class UploadStatus
{
  pending,
  completed,
  cancelled,
  expired,
  unknown
};

inline UploadStatus
upload_status_from_string (std::string_view value)
{
  if (value == "pending")
    return UploadStatus::pending;
  if (value == "completed")
    return UploadStatus::completed;
  if (value == "cancelled")
    return UploadStatus::cancelled;
  if (value == "expired")
    return UploadStatus::expired;
  return UploadStatus::unknown;
}

/// @brief Lifetime of the resulting file, measured from its creation.
struct FileExpirationAfter
{
  std::int64_t seconds = 3600;

  [[nodiscard]] core::json
  to_json () const
  {
    if (seconds < 3600 || seconds > 2592000)
      throw core::Error (core::ErrorCode::invalid_argument,
                         "file expiration seconds must be between 3600 and "
                         "2592000");
    return { { "anchor", "created_at" }, { "seconds", seconds } };
  }
};

struct UploadCreateRequest
{
  std::string filename;
  std::string mime_type;
  std::int64_t bytes = 0;
  FilePurpose purpose = FilePurpose::unknown;
  std::optional<FileExpirationAfter> expires_after = std::nullopt;

  [[nodiscard]] core::json
  to_json () const
  {
    switch (purpose)
      {
      case FilePurpose::assistants:
      case FilePurpose::batch:
      case FilePurpose::fine_tune:
      case FilePurpose::vision:
        break;
      default:
        throw core::Error (core::ErrorCode::invalid_argument,
                           "unsupported Uploads API file purpose");
      }

    core::json body = { { "filename", filename },
                        { "mime_type", mime_type },
                        { "bytes", bytes },
                        { "purpose", to_string (purpose) } };
    if (expires_after)
      body["expires_after"] = expires_after->to_json ();
    return body;
  }
};

struct UploadCompleteRequest
{
  std::vector<std::string> part_ids;
  std::optional<std::string> md5 = std::nullopt;

  [[nodiscard]] core::json
  to_json () const
  {
    core::json body = { { "part_ids", part_ids } };
    if (md5)
      body["md5"] = *md5;
    return body;
  }
};

struct Upload
{
  core::UploadId id;
  std::string object;
  std::int64_t created_at = 0;
  std::int64_t expires_at = 0;
  std::string filename;
  std::int64_t bytes = 0;
  std::string purpose;
  UploadStatus status = UploadStatus::unknown;
  std::optional<FileObject> file;
  core::json raw;

  static Upload
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      Upload upload;
      upload.id = source.at ("id").get<core::UploadId> ();
      upload.object = source.value ("object", "upload");
      upload.created_at = source.at ("created_at").get<std::int64_t> ();
      upload.expires_at = source.at ("expires_at").get<std::int64_t> ();
      upload.filename = source.at ("filename").get<std::string> ();
      upload.bytes = source.at ("bytes").get<std::int64_t> ();
      upload.purpose = source.at ("purpose").get<std::string> ();
      upload.status = upload_status_from_string (
          source.at ("status").get<std::string> ());
      if (const auto file = source.find ("file");
          file != source.end () && !file->is_null ())
        upload.file = FileObject::from_json (*file);
      upload.raw = source;
      return upload;
    });
  }
};

struct UploadPart
{
  std::string id;
  std::string object;
  std::int64_t created_at = 0;
  core::UploadId upload_id;
  core::json raw;

  static UploadPart
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      UploadPart part;
      part.id = source.at ("id").get<std::string> ();
      part.object = source.at ("object").get<std::string> ();
      part.created_at = source.at ("created_at").get<std::int64_t> ();
      part.upload_id = source.at ("upload_id").get<core::UploadId> ();
      part.raw = source;
      return part;
    });
  }
};

/// @brief Operates on an existing HTTP client, which must outlive this API.
class UploadsApi
{
public:
  explicit UploadsApi (low::HttpClient &client) : client_ (client) {}

  Upload
  create (const UploadCreateRequest &request) const
  {
    return Upload::from_json (core::json_parse (low::uploads_create (
        client_, core::json_dump (request.to_json ()))));
  }

  UploadPart
  add_part (std::string_view upload_id, std::string data) const
  {
    http::MultipartForm form;
    form.files.push_back ({ "data", "part", std::move (data) });
    return UploadPart::from_json (core::json_parse (
        low::uploads_add_part (client_, upload_id, std::move (form))));
  }

  Upload
  complete (std::string_view upload_id,
            const UploadCompleteRequest &request) const
  {
    return Upload::from_json (core::json_parse (low::uploads_complete (
        client_, upload_id, core::json_dump (request.to_json ()))));
  }

  Upload
  cancel (std::string_view upload_id) const
  {
    return Upload::from_json (
        core::json_parse (low::uploads_cancel (client_, upload_id)));
  }

private:
  low::HttpClient &client_;
};
} // namespace openapipp::high
