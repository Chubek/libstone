#include <OpenAIpp/High/FineTuning.hpp>

#include <cassert>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace openapipp;
using core::json;
using Status = high::FineTuningJobStatus;

struct Mock : http::Transport
{
  std::vector<http::HttpRequest> requests;
  std::vector<http::HttpResponse> scripted;

  http::HttpResponse
  send (const http::HttpRequest &request,
        const core::CancellationToken &) override
  {
    requests.push_back (request);
    return scripted.at (requests.size () - 1);
  }

  void
  add (int status, const json &body)
  {
    http::HttpResponse response;
    response.status = status;
    response.body = body.dump ();
    response.request_id = "req-mock";
    scripted.push_back (std::move (response));
  }
};

json
job_payload (std::string id, std::string status)
{
  return {
    { "object", "fine_tuning.job" },
    { "id", std::move (id) },
    { "status", std::move (status) },
    { "model", "mock-model" },
    { "organization_id", "org-mock" },
    { "training_file", "file-training" },
    { "created_at", 1721764800 },
    { "result_files", json::array () },
    { "error", nullptr },
    { "fine_tuned_model", nullptr },
    { "finished_at", nullptr },
    { "trained_tokens", nullptr },
    { "validation_file", nullptr },
    { "seed", nullptr },
    { "estimated_finish", nullptr },
  };
}

void
lifecycle ()
{
  const std::string id = "ft/job +?#";
  const std::string path = "/fine_tuning/jobs/ft%2Fjob%20%2B%3F%23";
  auto mock = std::make_shared<Mock> ();
  mock->add (200, job_payload (id, "running"));
  auto pausing = job_payload (id, "pausing");
  pausing["error"] = json::object ();
  mock->add (200, pausing);
  mock->add (200, job_payload (id, "paused"));
  mock->add (200, job_payload (id, "queued"));
  mock->add (200, job_payload (id, "cancelled"));
  mock->add (400, { { "error", { { "code", "invalid_state" },
                                 { "message", "The job is already paused" } } } });

  low::HttpClient client ({}, mock);
  const high::FineTuningApi jobs (client);
  const auto running = jobs.retrieve (id);
  assert (running.id == id && running.status == Status::running);
  assert (!running.error && !running.fine_tuned_model && !running.finished_at
          && !running.trained_tokens && !running.validation_file && !running.seed
          && !running.estimated_finish && running.result_files.empty ());

  const auto paused_request = jobs.pause (id);
  assert (paused_request.status == Status::pausing && !paused_request.error);
  assert (paused_request.raw.at ("error") == json::object ());
  assert (jobs.retrieve (id).status == Status::paused);
  assert (jobs.resume (id).status == Status::queued);
  assert (jobs.cancel (id).status == Status::cancelled);

  try
    {
      (void) jobs.pause (id);
      assert (false);
    }
  catch (const core::ApiError &error)
    {
      assert (error.status () == 400 && error.request_id () == "req-mock");
      assert (error.api_code () == "invalid_state");
      assert (error.api_message () == "The job is already paused");
    }

  assert (mock->requests.size () == 6);
  for (const auto index : { 0, 2 })
    {
      const auto &request = mock->requests.at (index);
      assert (request.method == http::HttpMethod::get && request.path == path);
    }
  for (const auto index : { 1, 3, 5 })
    {
      const auto &request = mock->requests.at (index);
      assert (request.method == http::HttpMethod::post && request.body.empty ());
      assert (request.path == path + (index == 3 ? "/resume" : "/pause"));
    }
  assert (mock->requests.at (4).method == http::HttpMethod::post);
  assert (mock->requests.at (4).path == path + "/cancel");

  for (const auto operation : { &high::FineTuningApi::retrieve,
                                &high::FineTuningApi::cancel,
                                &high::FineTuningApi::pause,
                                &high::FineTuningApi::resume })
    {
      try
        {
          (void) (jobs.*operation) ("");
          assert (false);
        }
      catch (const std::invalid_argument &)
        {
        }
    }
  assert (mock->requests.size () == 6);
}

void
pagination ()
{
  auto mock = std::make_shared<Mock> ();
  auto unknown = job_payload ("ft/next", "future_state");
  unknown["future_field"] = { { "nested", 42 } };
  unknown["fine_tuned_model"] = "mock-fine-tuned-model";
  unknown["finished_at"] = 1721765000;
  unknown["trained_tokens"] = 2400;
  unknown["result_files"] = { "file-results" };
  unknown["validation_file"] = "file-validation";
  unknown["seed"] = 0;
  unknown["estimated_finish"] = 1721765100;
  unknown["metadata"] = { { "group", "synthetic" } };
  auto failed = job_payload ("ft-other", "failed");
  failed["error"] = { { "code", "invalid_file" }, { "message", "Invalid file" },
                      { "param", nullptr } };
  const json first_page = { { "object", "list" }, { "has_more", true },
                            { "data", json::array ({ failed, unknown }) } };
  mock->add (200, first_page);
  mock->add (200, { { "object", "list" }, { "has_more", false },
                   { "data", json::array () } });

  low::HttpClient client ({}, mock);
  const high::FineTuningApi jobs (client);
  auto page = jobs.list ({ { "limit", "2" }, { "metadata[group]", "synthetic" } });
  assert (page.has_more && page.data.size () == 2 && page.last_id == "ft/next");
  assert (page.raw == first_page);
  const auto &failure = page.data.front ();
  assert (failure.status == Status::failed && failure.error);
  assert (failure.error->code == "invalid_file" && !failure.error->param);
  const auto &job = page.data.back ();
  assert (job.status == Status::unknown && job.raw == unknown);
  assert (job.fine_tuned_model == "mock-fine-tuned-model");
  assert (job.finished_at == 1721765000 && job.trained_tokens == 2400);
  assert (job.result_files == std::vector<std::string>{ "file-results" });
  assert (job.validation_file == "file-validation" && job.seed == 0);
  assert (job.estimated_finish == 1721765100);
  assert (job.metadata.at ("group") == "synthetic");

  const auto next = jobs.list ({ { "after", *page.last_id }, { "limit", "2" } });
  assert (!next.has_more && next.data.empty () && !next.last_id);
  const auto &first_request = mock->requests.at (0);
  assert (first_request.method == http::HttpMethod::get);
  assert (core::append_query (first_request.path, first_request.query)
          == "/fine_tuning/jobs?limit=2&metadata%5Bgroup%5D=synthetic");
  const auto &next_request = mock->requests.at (1);
  assert (core::append_query (next_request.path, next_request.query)
          == "/fine_tuning/jobs?after=ft%2Fnext&limit=2");
}
} // namespace

int
main ()
{
  lifecycle ();
  pagination ();
}
