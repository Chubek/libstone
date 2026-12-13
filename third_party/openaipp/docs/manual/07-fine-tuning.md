# Chapter 7: Fine-tuning

The Fine-tuning API lets you create custom models by training on your own
datasets. The process involves uploading training data, creating a fine-tuning
job, and monitoring progress.

## Low-Level API

```cpp
namespace low = openapipp::low;

low::HttpClient http(low::from_env());

// Create a fine-tuning job
std::string result = low::fine_tuning_jobs_create(http, R"({
  "model": "gpt-4o-2024-08-06",
  "training_file": "file-abc123"
})");

// List all fine-tuning jobs
std::string jobs = low::fine_tuning_jobs_list(http);

// Retrieve a specific job
std::string job = low::fine_tuning_jobs_retrieve(http, "ftjob-abc123");

// Cancel a job
std::string cancel = low::fine_tuning_jobs_cancel(http, "ftjob-abc123");

// Pause or resume a job
std::string pausing = low::fine_tuning_jobs_pause(http, "ftjob-to-pause");
std::string resumed = low::fine_tuning_jobs_resume(http, "ftjob-already-paused");

// List job events
std::string events = low::fine_tuning_jobs_events_list(http, "ftjob-abc123");
std::string checkpoints = low::fine_tuning_jobs_checkpoints_list(http, "ftjob-abc123");
```

## Typed Job Lifecycle

Include `<OpenAIpp/High/FineTuning.hpp>` explicitly to use `FineTuningApi`
with an existing low-level client. The typed API also exposes `cancel(id)`.

```cpp
#include <OpenAIpp/High/FineTuning.hpp>

namespace high = openapipp::high;
namespace low = openapipp::low;

low::HttpClient http(low::from_env());
high::FineTuningApi jobs(http);

auto page = jobs.list({{"limit", "20"}});
if (page.has_more && page.last_id)
    page = jobs.list({{"after", *page.last_id}, {"limit", "20"}});

auto pausing = jobs.pause("ftjob-to-pause");
auto job = jobs.retrieve("ftjob-to-pause");
if (job.status == high::FineTuningJobStatus::paused)
    auto resumed = jobs.resume(job.id);
```

The job status can be `validating_files`, `queued`, `running`, `pausing`,
`paused`, `succeeded`, `failed`, or `cancelled`. Pause can return `pausing`
while the operation completes, and resume can return `queued` while the job
waits for resources. If the operation is unsupported or the current state
doesn't allow it, the API can return HTTP 400 as `openapipp::core::ApiError`.

Nullable fields such as `finished_at`, `fine_tuned_model`, and `trained_tokens`
are represented as `std::optional`; a null or empty error object means there
is no job error. Future status values map to `FineTuningJobStatus::unknown`
and remain available in `job.raw`. List results supply `data` and `has_more`;
`last_id` is derived from the final job and is absent on an empty page.

## Hyperparameters

Fine-tuning jobs accept optional hyperparameters:

- `n_epochs`: Number of training epochs (default: auto)
- `batch_size`: Batch size for training (default: auto)
- `learning_rate_multiplier`: Learning rate multiplier (default: auto)

## Next Steps

The next chapter covers the Assistants API for building AI agents with tools,
threads, and persistent state.
