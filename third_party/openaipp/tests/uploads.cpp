#include <OpenAIpp/High/Uploads.hpp>

#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace
{
using namespace openapipp;
using core::json;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::vector<http::HttpResponse> responses;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    return responses.at (requests.size () - 1);
  }

  void
  add (const json &body)
  {
    http::HttpResponse response;
    response.status = 200;
    response.body = body.dump ();
    responses.push_back (std::move (response));
  }
};

void
lifecycle ()
{
  constexpr std::int64_t file_size = 4294967297;
  constexpr std::int64_t upload_expiry = 1719188511;
  constexpr std::int64_t file_expiry = 1719192111;
  const json pending = { { "id", "upload/demo" },
                         { "object", "upload" },
                         { "created_at", 1719184911 },
                         { "expires_at", upload_expiry },
                         { "filename", "training.jsonl" },
                         { "bytes", file_size },
                         { "purpose", "fine-tune" },
                         { "status", "pending" },
                         { "file", nullptr } };
  const json part = { { "id", "part_b" },
                      { "object", "upload.part" },
                      { "created_at", 1719184922 },
                      { "upload_id", "upload/demo" } };
  json completed = pending;
  completed["status"] = "completed";
  completed["file"] = { { "id", "file-demo" },
                        { "object", "file" },
                        { "created_at", 1719184950 },
                        { "expires_at", file_expiry },
                        { "filename", "training.jsonl" },
                        { "bytes", nullptr },
                        { "purpose", "fine-tune" },
                        { "status", "processed" } };
  json cancel_pending = pending;
  cancel_pending["id"] = "upload_cancel";
  cancel_pending.erase ("file");
  json cancelled = cancel_pending;
  cancelled["status"] = "cancelled";

  auto mock = std::make_shared<Mock> ();
  mock->add (pending);
  mock->add (part);
  json other_part = part;
  other_part["id"] = "part_a";
  mock->add (other_part);
  mock->add (completed);
  mock->add (cancel_pending);
  mock->add (cancelled);

  low::HttpClient client (core::ClientConfig{}, mock);
  high::UploadsApi uploads (client);
  high::UploadCreateRequest create{ "training.jsonl", "application/jsonl",
                                    file_size, high::FilePurpose::fine_tune,
                                    high::FileExpirationAfter{ 3600 } };
  const auto upload = uploads.create (create);
  assert (upload.id.value () == "upload/demo" && upload.object == "upload");
  assert (upload.created_at == 1719184911);
  assert (upload.expires_at == upload_expiry);
  assert (upload.bytes == file_size);
  assert (upload.status == high::UploadStatus::pending);
  assert (upload.filename == create.filename && upload.purpose == "fine-tune");
  assert (!upload.file && upload.raw.at ("file").is_null ());
  assert (mock->requests.at (0).method == http::HttpMethod::post);
  assert (mock->requests.at (0).path == "/uploads");
  const auto create_body = json::parse (
      std::get<std::string> (mock->requests.at (0).body.value));
  const json expiration = { { "anchor", "created_at" }, { "seconds", 3600 } };
  assert (create_body.at ("bytes") == file_size);
  assert (create_body.at ("filename") == "training.jsonl");
  assert (create_body.at ("mime_type") == "application/jsonl");
  assert (create_body.at ("purpose") == "fine-tune");
  assert (create_body.at ("expires_after") == expiration);

  const std::string binary ("\x00\xff\x01\r\n\x00", 6);
  const auto part_b = uploads.add_part (upload.id.value (), binary);
  const auto part_a = uploads.add_part (upload.id.value (), "other data");
  assert (part_b.id == "part_b" && part_b.object == "upload.part");
  assert (part_b.created_at == 1719184922 && part_b.upload_id == upload.id);
  assert (mock->requests.at (1).method == http::HttpMethod::post);
  assert (mock->requests.at (1).path == "/uploads/upload%2Fdemo/parts");
  const auto &form
      = std::get<http::MultipartForm> (mock->requests.at (1).body.value);
  assert (form.fields.empty () && form.files.size () == 1);
  assert (form.files.front ().name == "data");
  assert (form.files.front ().content_type == "application/octet-stream");
  assert (form.files.front ().content == binary);

  const high::UploadCompleteRequest completion{
    { part_a.id, part_b.id }, "d41d8cd98f00b204e9800998ecf8427e"
  };
  const auto result = uploads.complete (upload.id.value (), completion);
  assert (result.status == high::UploadStatus::completed);
  assert (result.expires_at == upload_expiry && result.file.has_value ());
  assert (result.file->id.value () == "file-demo");
  assert (result.file->expires_at == file_expiry);
  assert (result.file->bytes == 0 && result.file->raw.at ("bytes").is_null ());
  assert (json (*result.file).at ("bytes").is_null ());
  assert (mock->requests.at (3).method == http::HttpMethod::post);
  assert (mock->requests.at (3).path == "/uploads/upload%2Fdemo/complete");
  const auto complete_body = json::parse (
      std::get<std::string> (mock->requests.at (3).body.value));
  assert (complete_body.at ("part_ids")
          == json::array ({ "part_a", "part_b" }));
  assert (complete_body.at ("md5") == *completion.md5);
  assert (!high::UploadCompleteRequest{}.to_json ().contains ("md5"));

  create.expires_after.reset ();
  const auto to_cancel = uploads.create (create);
  assert (!to_cancel.file && !to_cancel.raw.contains ("file"));
  const auto cancel_create = json::parse (
      std::get<std::string> (mock->requests.at (4).body.value));
  assert (!cancel_create.contains ("expires_after"));
  const auto stopped = uploads.cancel (to_cancel.id.value ());
  assert (stopped.status == high::UploadStatus::cancelled && !stopped.file);
  assert (stopped.id != result.id && mock->requests.size () == 6);
  assert (mock->requests.at (5).method == http::HttpMethod::post);
  assert (mock->requests.at (5).path == "/uploads/upload_cancel/cancel");
  assert (std::get<std::string> (mock->requests.at (5).body.value) == "{}");
}

void
validation ()
{
  auto mock = std::make_shared<Mock> ();
  low::HttpClient client (core::ClientConfig{}, mock);
  high::UploadsApi uploads (client);
  high::UploadCreateRequest request{ "example.bin", "application/octet-stream",
                                     1, high::FilePurpose::assistants };
  const auto rejects_create = [&] {
    try
      {
        (void) uploads.create (request);
        assert (false);
      }
    catch (const core::Error &error)
      {
        assert (error.code () == core::ErrorCode::invalid_argument);
      }
  };
  for (const auto purpose : { high::FilePurpose::assistants,
                              high::FilePurpose::batch,
                              high::FilePurpose::fine_tune,
                              high::FilePurpose::vision })
    {
      request.purpose = purpose;
      assert (request.to_json ().at ("purpose") == high::to_string (purpose));
    }
  for (const auto purpose : { high::FilePurpose::user_data,
                              high::FilePurpose::evals,
                              high::FilePurpose::unknown })
    {
      request.purpose = purpose;
      rejects_create ();
    }
  request.purpose = high::FilePurpose::assistants;
  for (const auto seconds : { 3600, 2592000 })
    {
      request.expires_after = high::FileExpirationAfter{ seconds };
      assert (request.to_json ().at ("expires_after").at ("seconds")
              == seconds);
    }
  for (const auto seconds : { 3599, 2592001 })
    {
      request.expires_after = high::FileExpirationAfter{ seconds };
      rejects_create ();
    }
  assert (mock->requests.empty ());
  assert (high::upload_status_from_string ("expired")
          == high::UploadStatus::expired);
  assert (high::upload_status_from_string ("future-status")
          == high::UploadStatus::unknown);

  const auto zero = high::FileObject::from_json (
      { { "id", "file-zero" }, { "bytes", 0 }, { "expires_at", nullptr } });
  assert (zero.bytes == 0 && !zero.expires_at);
  assert (json (zero).at ("bytes") == 0);
  const auto legacy
      = high::FileObject::from_json ({ { "id", "file-legacy" } });
  assert (legacy.bytes == 0 && !legacy.raw.contains ("bytes"));
}
} // namespace

int
main ()
{
  lifecycle ();
  validation ();
}
