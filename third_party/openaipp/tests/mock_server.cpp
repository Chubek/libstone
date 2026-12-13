#include <OpenAIpp/Streaming.hpp>

#include <cassert>
#include <thread>

int main ()
{
  using namespace openapipp;
  httplib::Server server;
  server.Post ("/v1/responses", [] (const httplib::Request &req, httplib::Response &res) {
    const auto body = core::json_parse (req.body);
    assert (body.at ("stream") == true);
    assert (req.get_header_value ("Accept") == "text/event-stream");
    res.set_header ("x-request-id", "req-local");
    if (body.at ("model") == "fail")
      {
        res.status = 429;
        res.set_content (R"({"error":{"message":"rate limited","type":null}})", "application/json");
      }
    else
      res.set_content ("event: local\r\ndata: {\"type\":\"delta\",\"delta\":\"ok\"}\r\n\r\ndata: [DONE]\n\ndata: invalid\n\n", "text/event-stream");
  });
  server.Post ("/v1/files", [] (const httplib::Request &req, httplib::Response &res) {
    assert (req.is_multipart_form_data () && req.form.has_file ("file"));
    assert (req.form.get_file ("file").content == std::string ("a\0b", 3));
    res.set_content (R"({"id":"file_1"})", "application/json");
  });
  server.Get ("/v1/files/file_1/content", [] (const auto &, httplib::Response &res) {
    res.set_content (std::string ("a\0b", 3), "application/octet-stream");
  });
  const auto port = server.bind_to_any_port ("127.0.0.1");
  assert (port > 0);
  std::thread listener ([&] { server.listen_after_bind (); });
  server.wait_until_ready ();
  core::ClientConfig config;
  config.base_url = "http://127.0.0.1:" + std::to_string (port) + "/v1";
  config.timeout_seconds = 3;
  config.retry.max_attempts = 1;
  high::Client client (config);
  high::ResponseRequest req;
  req.model = "mock";
  req.input = std::string ("test");
  auto read = [] (const high::ResponseStreamEvent &ev) {
    assert (ev.type == "delta" && ev.event_name == "local" && ev.delta == "ok");
  };
  auto summary = stream::stream_responses (client, req, read);
  assert (summary.done && summary.events == 1 && summary.status == 200 && summary.request_id == "req-local");
  struct Stop {};
  try { stream::stream_responses (client, req, [] (const auto &) { throw Stop{}; }); assert (false); }
  catch (const Stop &) {}
  core::CancellationSource source;
  try { stream::stream_responses (client, req, [&] (const auto &) { source.cancel (); }, {}, source.token ()); assert (false); }
  catch (const core::CancelledError &) {}
  req.model = "fail";
  try { stream::stream_responses (client, req, read); assert (false); }
  catch (const core::ApiError &e) { assert (e.status () == 429 && e.request_id () == "req-local"); }
  high::FileUpload upload;
  upload.filename = "file.bin";
  upload.content = std::string ("a\0b", 3);
  const auto file = client.files ().upload (upload);
  assert (client.files ().content (file.id.value ()) == upload.content);
  server.stop ();
  listener.join ();
}
