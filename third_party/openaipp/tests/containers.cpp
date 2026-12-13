#include <OpenAIpp/Low/Low.hpp>

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{
using namespace openapipp;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::string response_body = R"({"object":"mock"})";

  http::HttpResponse send (const http::HttpRequest &request,
                           const core::CancellationToken &) override
  {
    requests.push_back (request);
    http::HttpResponse response;
    response.status = 200;
    response.body = response_body;
    return response;
  }

  const http::HttpRequest &
  check_request (http::HttpMethod method, std::string_view path) const
  {
    const auto &request = requests.back ();
    assert (request.method == method);
    assert (request.path == path);
    return request;
  }
};

template <class Function>
void rejects_empty_id (Function call)
{
  try
    {
      call ();
      assert (false);
    }
  catch (const std::invalid_argument &)
    {
    }
}

void container_checks (low::HttpClient &client, const Mock &mock)
{
  using http::HttpMethod;
  assert (low::containers_list (client) == mock.response_body);
  assert (mock.check_request (HttpMethod::get, "/containers").query.empty ());
  low::containers_list (client, { { "limit", "3" }, { "order", "asc" },
                                 { "after", "cntr/old" },
                                 { "name", "a & b" } });
  const auto &list = mock.check_request (HttpMethod::get, "/containers");
  assert (core::append_query (list.path, list.query)
          == "/containers?limit=3&order=asc&after=cntr%2Fold&name=a%20%26%20b");

  const std::string create_body = R"({"name":"example","memory_limit":"4g"})";
  assert (low::containers_create (client, create_body) == mock.response_body);
  const auto &created = mock.check_request (HttpMethod::post, "/containers");
  assert (created.body.content_type == "application/json");
  assert (std::get<std::string> (created.body.value) == create_body);

  low::containers_retrieve (client, "cntr/a b");
  mock.check_request (HttpMethod::get, "/containers/cntr%2Fa%20b");
  low::containers_delete (client, "cntr/a b");
  mock.check_request (HttpMethod::del, "/containers/cntr%2Fa%20b");
}

void container_file_checks (low::HttpClient &client, Mock &mock)
{
  using http::HttpMethod;
  const std::string_view container_id = "cntr/a b";
  const std::string_view file_id = "file%/a?b";
  const std::string files_path = "/containers/cntr%2Fa%20b/files";
  const std::string file_path = files_path + "/file%25%2Fa%3Fb";
  const std::string binary ("a\0b\xff", 4);

  low::container_files_list (client, container_id);
  assert (mock.check_request (HttpMethod::get, files_path).query.empty ());
  low::container_files_list (client, container_id,
                             { { "limit", "2" }, { "order", "desc" },
                               { "after", "file/old" } });
  const auto &list = mock.check_request (HttpMethod::get, files_path);
  assert (core::append_query (list.path, list.query)
          == files_path + "?limit=2&order=desc&after=file%2Fold");

  const std::string attachment_id = "file\"\\id";
  assert (low::container_files_create (client, container_id, attachment_id)
          == mock.response_body);
  const auto &attachment = mock.check_request (HttpMethod::post, files_path);
  assert (attachment.body.content_type == "application/json");
  const auto body
      = core::json_parse (std::get<std::string> (attachment.body.value));
  assert (body == core::json ({ { "file_id", attachment_id } }));

  assert (low::container_files_create (client, container_id, "sample.bin",
                                       binary)
          == mock.response_body);
  const auto &upload = mock.check_request (HttpMethod::post, files_path);
  assert (upload.body.content_type == "multipart/form-data");
  const auto &form = std::get<http::MultipartForm> (upload.body.value);
  assert (form.fields.empty () && form.files.size () == 1);
  const auto &part = form.files.front ();
  assert (part.name == "file" && part.filename == "sample.bin");
  assert (part.content == binary);
  assert (part.content_type == "application/octet-stream");

  low::container_files_retrieve (client, container_id, file_id);
  mock.check_request (HttpMethod::get, file_path);
  low::container_files_delete (client, container_id, file_id);
  mock.check_request (HttpMethod::del, file_path);

  mock.response_body = binary;
  assert (low::container_files_content (client, container_id, file_id)
          == binary);
  const auto &download
      = mock.check_request (HttpMethod::get, file_path + "/content");
  assert (http::header_value (download.headers, "Accept")
          == "application/octet-stream");
}

void empty_id_checks (low::HttpClient &client, const Mock &mock)
{
  const auto request_count = mock.requests.size ();
  rejects_empty_id ([&] { low::containers_retrieve (client, ""); });
  rejects_empty_id ([&] { low::containers_delete (client, ""); });
  rejects_empty_id ([&] { low::container_files_list (client, ""); });
  rejects_empty_id ([&] { low::container_files_create (client, "", "file"); });
  rejects_empty_id ([&] { low::container_files_create (client, "cntr", ""); });
  rejects_empty_id (
      [&] { low::container_files_create (client, "", "file.bin", "data"); });
  rejects_empty_id (
      [&] { low::container_files_retrieve (client, "", "file"); });
  rejects_empty_id (
      [&] { low::container_files_retrieve (client, "cntr", ""); });
  rejects_empty_id ([&] { low::container_files_delete (client, "", "file"); });
  rejects_empty_id ([&] { low::container_files_delete (client, "cntr", ""); });
  rejects_empty_id ([&] { low::container_files_content (client, "", "file"); });
  rejects_empty_id ([&] { low::container_files_content (client, "cntr", ""); });
  assert (mock.requests.size () == request_count);
}
} // namespace

int main ()
{
  const auto mock = std::make_shared<Mock> ();
  low::HttpClient client ({}, mock);
  container_checks (client, *mock);
  container_file_checks (client, *mock);
  empty_id_checks (client, *mock);
}
