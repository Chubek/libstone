/// @file OpenAIpp/High/Files.hpp
/// @brief Typed file metadata and upload descriptions.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <OpenAIpp/High/Common.hpp>
#include <OpenAIpp/Types.hpp>

namespace openapipp::high
{
/// @brief File purposes accepted by the Files API.
enum class FilePurpose
{
  assistants,
  batch,
  fine_tune,
  vision,
  user_data,
  evals,
  unknown
};

inline std::string_view
to_string (FilePurpose purpose)
{
  switch (purpose)
    {
    case FilePurpose::assistants:
      return "assistants";
    case FilePurpose::batch:
      return "batch";
    case FilePurpose::fine_tune:
      return "fine-tune";
    case FilePurpose::vision:
      return "vision";
    case FilePurpose::user_data:
      return "user_data";
    case FilePurpose::evals:
      return "evals";
    case FilePurpose::unknown:
      return "unknown";
    }
  return "unknown";
}

inline FilePurpose
file_purpose_from_string (std::string_view value)
{
  if (value == "assistants")
    return FilePurpose::assistants;
  if (value == "batch")
    return FilePurpose::batch;
  if (value == "fine-tune" || value == "fine_tune")
    return FilePurpose::fine_tune;
  if (value == "vision")
    return FilePurpose::vision;
  if (value == "user_data")
    return FilePurpose::user_data;
  if (value == "evals")
    return FilePurpose::evals;
  return FilePurpose::unknown;
}

/// @brief Metadata for an uploaded file.
struct FileObject
{
  core::FileId id;
  std::string object;
  /// Reports zero when the size is unavailable; raw preserves a JSON null.
  std::int64_t bytes = 0;
  std::int64_t created_at = 0;
  std::string filename;
  std::string purpose;
  std::string status;
  core::json raw;
  std::optional<std::int64_t> expires_at = std::nullopt;

  [[nodiscard]] FilePurpose
  purpose_kind () const
  {
    return file_purpose_from_string (purpose);
  }

  static FileObject
  from_json (const core::json &source)
  {
    return detail::decode ([&] {
      FileObject file;
      file.id = core::FileId (source.at ("id").get<std::string> ());
      file.object = source.value ("object", "file");
      if (const auto bytes = source.find ("bytes");
          bytes != source.end () && !bytes->is_null ())
        file.bytes = bytes->get<std::int64_t> ();
      file.created_at = source.value ("created_at", std::int64_t{ 0 });
      file.filename = source.value ("filename", "");
      file.purpose = source.value ("purpose", "");
      file.status = source.value ("status", "");
      if (const auto expiry = source.find ("expires_at");
          expiry != source.end () && !expiry->is_null ())
        file.expires_at = expiry->get<std::int64_t> ();
      file.raw = source;
      return file;
    });
  }
};

inline void
to_json (core::json &target, const FileObject &file)
{
  target = { { "id", file.id.value () }, { "object", file.object },
             { "bytes", file.bytes }, { "created_at", file.created_at },
             { "filename", file.filename }, { "purpose", file.purpose } };
  if (file.bytes == 0 && file.raw.contains ("bytes")
      && file.raw.at ("bytes").is_null ())
    target["bytes"] = nullptr;
  if (!file.status.empty ())
    target["status"] = file.status;
  if (file.expires_at)
    target["expires_at"] = *file.expires_at;
}

inline void
from_json (const core::json &source, FileObject &file)
{
  file = FileObject::from_json (source);
}

/// @brief A file upload request with raw bytes and a purpose.
struct FileUpload
{
  std::string filename;
  std::string content;
  FilePurpose purpose = FilePurpose::user_data;
  std::string content_type = "application/octet-stream";
  core::Metadata extra_fields;
};

using FilePage = core::Page<FileObject>;
} // namespace openapipp::high
