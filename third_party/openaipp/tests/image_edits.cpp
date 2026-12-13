#include <OpenAIpp/High/Images.hpp>

#include <cassert>
#include <memory>
#include <string>
#include <string_view>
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
  std::string body;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    http::HttpResponse response;
    response.status = 200;
    response.body = body;
    return response;
  }
};

const http::HttpRequest &
check_post (const Mock &mock, std::string_view content_type)
{
  const auto &request = mock.requests.back ();
  assert (request.method == http::HttpMethod::post);
  assert (request.path == "/images/edits");
  assert (request.body.content_type == content_type);
  return request;
}

void
raw_edits ()
{
  const auto mock = std::make_shared<Mock> ();
  mock->body = R"({"created":1})";
  low::HttpClient client ({}, mock);
  const std::string body
      = R"({"images":[{"file_id":"file-input"}],"prompt":"Use watercolors"})";

  assert (low::images_edit_json (client, body) == mock->body);
  const auto &json_post = check_post (*mock, "application/json");
  assert (std::get<std::string> (json_post.body.value) == body);

  http::MultipartForm form;
  form.fields.push_back ({ "prompt", "Use watercolors" });
  form.files.push_back ({ "image", "input.png", "mock-png", "image/png" });
  assert (low::images_edit (client, std::move (form)) == mock->body);
  const auto &multipart_post = check_post (*mock, "multipart/form-data");
  const auto &parts = std::get<http::MultipartForm> (multipart_post.body.value);
  assert (parts.fields.at (0).name == "prompt");
  assert (parts.fields.at (0).value == "Use watercolors");
  assert (parts.files.at (0).name == "image");
  assert (parts.files.at (0).filename == "input.png");
  assert (parts.files.at (0).content == "mock-png");
  assert (parts.files.at (0).content_type == "image/png");
  assert (mock->requests.size () == 2);
}

void
typed_edits ()
{
  const auto mock = std::make_shared<Mock> ();
  low::HttpClient client ({}, mock);
  mock->body = R"({
    "created": 1713833628,
    "data": [
      {"b64_json":"AA==","image_extension":1},
      {"url":"https://example.test/output.png","revised_prompt":"Watercolors"}
    ],
    "background": "opaque",
    "output_format": "png",
    "size": "1024x1024",
    "quality": "high",
    "safety_identifier": null,
    "usage": {"total_tokens":10,"usage_extension":2},
    "svg_usage": {"author_tokens":3},
    "response_extension": true
  })";

  high::ImageEditRequest request;
  request.prompt = "Apply a watercolor effect";
  request.images = {
    { .image_url = "https://example.test/source.png?size=128" },
    { .file_id = "file-reference" },
    { .image_url = "data:image/png;base64,AA==" },
  };
  request.mask = high::ImageRef{ .file_id = "file-mask" };
  request.extra["output_format"] = "png";

  const auto response = high::images_edit (client, request);
  const auto &post = check_post (*mock, "application/json");
  assert (http::header_value (post.headers, "Accept") == "application/json");
  const auto body = json::parse (std::get<std::string> (post.body.value));
  assert (body == json::parse (R"({
    "images": [
      {"image_url":"https://example.test/source.png?size=128"},
      {"file_id":"file-reference"},
      {"image_url":"data:image/png;base64,AA=="}
    ],
    "prompt":"Apply a watercolor effect",
    "mask":{"file_id":"file-mask"},
    "output_format":"png"
  })"));
  assert (response.created == 1713833628);
  assert (response.data.size () == 2);
  assert (response.data[0].b64_json == "AA==" && response.data[0].url.empty ());
  assert (response.data[0].raw.at ("image_extension") == 1);
  assert (response.data[1].url == "https://example.test/output.png");
  assert (response.data[1].revised_prompt == "Watercolors");
  assert (response.data[1].b64_json.empty ());
  assert (response.background == "opaque" && response.output_format == "png");
  assert (response.size == "1024x1024" && response.quality == "high");
  assert (response.safety_identifier.empty ());
  assert (response.usage.at ("usage_extension") == 2);
  assert (response.svg_usage.at ("author_tokens") == 3);
  assert (response.raw == json::parse (mock->body));
  assert (mock->requests.size () == 1);

  mock->body = R"({"created":1})";
  request.images.resize (16, high::ImageRef{ .file_id = "file-source" });
  request.model = "gpt-image-2.5-flare";
  request.mask.reset ();
  request.markup = high::ImageRef{ .image_url = "data:image/png;base64,AQ==" };
  const auto minimal_response = high::images_edit (client, request);
  assert (minimal_response.data.empty () && minimal_response.usage.is_null ());
  const auto markup_body = json::parse (
      std::get<std::string> (check_post (*mock, "application/json").body.value));
  assert (markup_body.at ("model") == "gpt-image-2.5-flare");
  assert (markup_body.at ("markup").at ("image_url")
          == "data:image/png;base64,AQ==");
  assert (!markup_body.contains ("mask"));
  assert (markup_body.at ("images").size () == 16);
  assert (mock->requests.size () == 2);
}

void
invalid_edits ()
{
  const auto mock = std::make_shared<Mock> ();
  low::HttpClient client ({}, mock);
  const auto rejected = [&] (const high::ImageEditRequest &request) {
    try
      {
        (void) high::images_edit (client, request);
        assert (false);
      }
    catch (const core::Error &error)
      {
        assert (error.code () == core::ErrorCode::invalid_argument);
      }
    assert (mock->requests.empty ());
  };

  const high::ImageRef source{ .file_id = "file-source" };
  high::ImageEditRequest request;
  request.prompt = "Apply a watercolor effect";
  rejected (request);
  request.images.assign (17, source);
  rejected (request);
  request.images = { source };
  request.prompt.clear ();
  rejected (request);
  request.prompt = "Apply a watercolor effect";

  request.images = { {} };
  rejected (request);
  request.images = { { .image_url = "", .file_id = "file-source" } };
  rejected (request);
  request.images = { { .image_url = "https://example.test/source.png",
                       .file_id = "file-source" } };
  rejected (request);
  request.images = { { .file_id = "" } };
  rejected (request);
  request.images = { source };
  request.mask = high::ImageRef{};
  rejected (request);
  request.mask = source;
  request.markup = source;
  rejected (request);
  request.mask.reset ();
  request.markup = high::ImageRef{ .image_url = "" };
  rejected (request);
  request.markup.reset ();
  request.extra["stream"] = true;
  rejected (request);
  request.extra = { { "images", json::array () } };
  rejected (request);
}
} // namespace

int
main ()
{
  raw_edits ();
  typed_edits ();
  invalid_edits ();
}
